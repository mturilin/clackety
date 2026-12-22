#!/usr/bin/env bash
set -euo pipefail

CERT_NAME="${1:-Clackety Local Dev}"
KEYCHAIN="$HOME/Library/Keychains/login.keychain-db"

if security find-identity -v -p codesigning "$KEYCHAIN" 2>/dev/null | grep -Fq "\"${CERT_NAME}\""; then
    echo "Valid code-signing certificate \"${CERT_NAME}\" already exists in login keychain."
    exit 0
fi

TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

cat > "$TMP_DIR/cert.cnf" <<EOF
[ req ]
default_bits       = 2048
distinguished_name = dn
x509_extensions    = codesign_ext
prompt             = no

[ dn ]
CN = ${CERT_NAME}

[ codesign_ext ]
basicConstraints       = critical, CA:false
keyUsage               = critical, digitalSignature
extendedKeyUsage       = critical, codeSigning
subjectKeyIdentifier   = hash
authorityKeyIdentifier = keyid:always
EOF

if ! security find-identity -p codesigning "$KEYCHAIN" 2>/dev/null | grep -Fq "\"${CERT_NAME}\""; then
    echo "Generating self-signed code-signing certificate \"${CERT_NAME}\"..."
    openssl req -x509 -newkey rsa:2048 -nodes \
        -keyout "$TMP_DIR/key.pem" \
        -out "$TMP_DIR/cert.pem" \
        -days 3650 \
        -config "$TMP_DIR/cert.cnf" 2>/dev/null

    # Use legacy PKCS#12 algorithms for compatibility with macOS `security import`.
    PASS="clackety-local-import"
    if openssl pkcs12 -help 2>&1 | grep -q -- '-legacy'; then
        openssl pkcs12 -export -legacy \
            -inkey "$TMP_DIR/key.pem" \
            -in "$TMP_DIR/cert.pem" \
            -out "$TMP_DIR/cert.p12" \
            -passout "pass:${PASS}"
    else
        openssl pkcs12 -export \
            -inkey "$TMP_DIR/key.pem" \
            -in "$TMP_DIR/cert.pem" \
            -out "$TMP_DIR/cert.p12" \
            -passout "pass:${PASS}"
    fi

    echo "Importing \"${CERT_NAME}\" into login keychain (allowing codesign access)..."
    security import "$TMP_DIR/cert.p12" \
        -k "$KEYCHAIN" \
        -P "$PASS" \
        -T /usr/bin/codesign \
        -T /usr/bin/security
else
    echo "Certificate \"${CERT_NAME}\" is already in login keychain; exporting to update trust..."
    security find-certificate -c "$CERT_NAME" -p "$KEYCHAIN" > "$TMP_DIR/cert.pem"
fi

if [[ "${SKIP_TRUST:-0}" == "1" ]]; then
    echo "Imported without setting trust (SKIP_TRUST=1)."
    exit 0
fi

echo "Trusting \"${CERT_NAME}\" for Code Signing (macOS will ask for Touch ID or your password)..."
security add-trusted-cert -r trustRoot -p codeSign -k "$KEYCHAIN" "$TMP_DIR/cert.pem"

echo "Verifying..."
security find-identity -v -p codesigning "$KEYCHAIN" | grep -F "\"${CERT_NAME}\""
echo "Done. Future builds will automatically sign with \"${CERT_NAME}\"."
