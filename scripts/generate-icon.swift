#!/usr/bin/env swift
import AppKit
import CoreGraphics
import Foundation

// Renders a crisp, tactile 1024x1024 macOS app icon for Clackety and packages
// it into Resources/AppIcon.icns using `iconutil`.

let rootURL = URL(fileURLWithPath: FileManager.default.currentDirectoryPath)
let resourcesURL = rootURL.appendingPathComponent("Resources", isDirectory: true)
let iconsetURL = rootURL.appendingPathComponent(".build/AppIcon.iconset", isDirectory: true)
let previewPath = CommandLine.arguments.count > 1 ? CommandLine.arguments[1] : nil

try FileManager.default.createDirectory(at: resourcesURL, withIntermediateDirectories: true)
try? FileManager.default.removeItem(at: iconsetURL)
try FileManager.default.createDirectory(at: iconsetURL, withIntermediateDirectories: true)

func makeColor(_ r: CGFloat, _ g: CGFloat, _ b: CGFloat, _ a: CGFloat = 1.0) -> CGColor {
    CGColor(srgbRed: r, green: g, blue: b, alpha: a)
}

func roundedRectPath(_ rect: CGRect, radius: CGFloat) -> CGPath {
    CGPath(roundedRect: rect, cornerWidth: radius, cornerHeight: radius, transform: nil)
}

func renderIcon(size: Int) -> NSBitmapImageRep {
    let rep = NSBitmapImageRep(
        bitmapDataPlanes: nil,
        pixelsWide: size,
        pixelsHigh: size,
        bitsPerSample: 8,
        samplesPerPixel: 4,
        hasAlpha: true,
        isPlanar: false,
        colorSpaceName: .deviceRGB,
        bytesPerRow: 0,
        bitsPerPixel: 0
    )!
    rep.size = NSSize(width: size, height: size)

    NSGraphicsContext.saveGraphicsState()
    let nsCtx = NSGraphicsContext(bitmapImageRep: rep)!
    nsCtx.imageInterpolation = .high
    NSGraphicsContext.current = nsCtx
    let ctx = nsCtx.cgContext

    let s = CGFloat(size) / 1024.0
    ctx.scaleBy(x: s, y: s)
    let cs = CGColorSpace(name: CGColorSpace.sRGB)!

    // macOS standard icon squircle bounds (824x824 centered in 1024x1024)
    let tileRect = CGRect(x: 100, y: 100, width: 824, height: 824)
    let tilePath = roundedRectPath(tileRect, radius: 185)

    // Soft outer drop shadow
    ctx.saveGState()
    ctx.setShadow(offset: CGSize(width: 0, height: -18), blur: 36, color: makeColor(0, 0, 0, 0.28))
    ctx.addPath(tilePath)
    ctx.setFillColor(makeColor(0.16, 0.19, 0.24))
    ctx.fillPath()
    ctx.restoreGState()

    // Clip to squircle tile: anodized slate-blue/charcoal aluminum plate
    ctx.saveGState()
    ctx.addPath(tilePath)
    ctx.clip()

    let bgGrad = CGGradient(
        colorsSpace: cs,
        colors: [
            makeColor(0.24, 0.29, 0.36),
            makeColor(0.13, 0.16, 0.21)
        ] as CFArray,
        locations: [0.0, 1.0]
    )!
    ctx.drawLinearGradient(bgGrad, start: CGPoint(x: 512, y: 924), end: CGPoint(x: 512, y: 100), options: [])

    // Subtle radial top sheen
    let sheenGrad = CGGradient(
        colorsSpace: cs,
        colors: [
            makeColor(0.45, 0.62, 0.84, 0.22),
            makeColor(0.45, 0.62, 0.84, 0.0)
        ] as CFArray,
        locations: [0.0, 1.0]
    )!
    ctx.drawRadialGradient(
        sheenGrad,
        startCenter: CGPoint(x: 380, y: 840),
        startRadius: 0,
        endCenter: CGPoint(x: 460, y: 740),
        endRadius: 520,
        options: [.drawsBeforeStartLocation]
    )

    // Recessed switch well around the keycap
    let wellRect = CGRect(x: 202, y: 196, width: 620, height: 620)
    ctx.addPath(roundedRectPath(wellRect, radius: 118))
    ctx.setFillColor(makeColor(0.06, 0.08, 0.11, 0.72))
    ctx.fillPath()
    ctx.addPath(roundedRectPath(wellRect, radius: 118))
    ctx.setStrokeColor(makeColor(1, 1, 1, 0.07))
    ctx.setLineWidth(4)
    ctx.strokePath()

    // Keycap base / sculpted skirt (warm retro IBM pebble-beige PBT)
    let baseRect = CGRect(x: 224, y: 214, width: 576, height: 576)
    let basePath = roundedRectPath(baseRect, radius: 100)
    ctx.saveGState()
    ctx.setShadow(offset: CGSize(width: 0, height: -16), blur: 28, color: makeColor(0, 0, 0, 0.55))
    ctx.addPath(basePath)
    ctx.setFillColor(makeColor(0.68, 0.65, 0.59))
    ctx.fillPath()
    ctx.restoreGState()

    ctx.saveGState()
    ctx.addPath(basePath)
    ctx.clip()
    let skirtGrad = CGGradient(
        colorsSpace: cs,
        colors: [
            makeColor(0.84, 0.81, 0.75),
            makeColor(0.71, 0.68, 0.62),
            makeColor(0.55, 0.52, 0.46)
        ] as CFArray,
        locations: [0.0, 0.52, 1.0]
    )!
    ctx.drawLinearGradient(skirtGrad, start: CGPoint(x: 512, y: 790), end: CGPoint(x: 512, y: 214), options: [])

    // Subtle side-wall shading for crisp 3D trapezoid feel (seams tucked under rounded top corners)
    let leftWall = CGMutablePath()
    leftWall.move(to: CGPoint(x: 224, y: 214))
    leftWall.addLine(to: CGPoint(x: 224, y: 790))
    leftWall.addLine(to: CGPoint(x: 342, y: 696))
    leftWall.addLine(to: CGPoint(x: 342, y: 368))
    leftWall.closeSubpath()
    ctx.addPath(leftWall)
    ctx.setFillColor(makeColor(1, 1, 1, 0.12))
    ctx.fillPath()

    let rightWall = CGMutablePath()
    rightWall.move(to: CGPoint(x: 800, y: 214))
    rightWall.addLine(to: CGPoint(x: 800, y: 790))
    rightWall.addLine(to: CGPoint(x: 682, y: 696))
    rightWall.addLine(to: CGPoint(x: 682, y: 368))
    rightWall.closeSubpath()
    ctx.addPath(rightWall)
    ctx.setFillColor(makeColor(0, 0, 0, 0.10))
    ctx.fillPath()

    let frontWall = CGMutablePath()
    frontWall.move(to: CGPoint(x: 224, y: 214))
    frontWall.addLine(to: CGPoint(x: 800, y: 214))
    frontWall.addLine(to: CGPoint(x: 682, y: 368))
    frontWall.addLine(to: CGPoint(x: 342, y: 368))
    frontWall.closeSubpath()
    ctx.addPath(frontWall)
    ctx.setFillColor(makeColor(0, 0, 0, 0.16))
    ctx.fillPath()

    // Tiny classic IBM-blue accent stripe on the lower front skirt
    let stripeRect = CGRect(x: 452, y: 252, width: 120, height: 14)
    ctx.addPath(roundedRectPath(stripeRect, radius: 7))
    ctx.setFillColor(makeColor(0.14, 0.52, 0.86, 0.92))
    ctx.fillPath()
    ctx.restoreGState()

    // Sculpted keycap top dish (shifted slightly upward for realistic 3/4 top-down profile)
    let topRect = CGRect(x: 282, y: 314, width: 460, height: 432)
    let topPath = roundedRectPath(topRect, radius: 70)

    ctx.saveGState()
    ctx.addPath(topPath)
    ctx.clip()
    let topGrad = CGGradient(
        colorsSpace: cs,
        colors: [
            makeColor(0.92, 0.90, 0.85),
            makeColor(0.97, 0.95, 0.91),
            makeColor(0.89, 0.86, 0.80)
        ] as CFArray,
        locations: [0.0, 0.55, 1.0]
    )!
    ctx.drawLinearGradient(topGrad, start: CGPoint(x: 512, y: 746), end: CGPoint(x: 512, y: 314), options: [])

    // Gentle concave cylindrical dish shadow
    let dishGrad = CGGradient(
        colorsSpace: cs,
        colors: [
            makeColor(0.45, 0.42, 0.36, 0.10),
            makeColor(1, 1, 1, 0.0)
        ] as CFArray,
        locations: [0.0, 1.0]
    )!
    ctx.drawRadialGradient(
        dishGrad,
        startCenter: CGPoint(x: 512, y: 540),
        startRadius: 0,
        endCenter: CGPoint(x: 512, y: 530),
        endRadius: 235,
        options: [.drawsBeforeStartLocation]
    )
    ctx.restoreGState()

    // Crisp rim highlight on top face
    ctx.addPath(topPath)
    ctx.setStrokeColor(makeColor(1.0, 0.99, 0.96, 0.78))
    ctx.setLineWidth(5)
    ctx.strokePath()

    // Legend: classic crisp dye-sub 'C' paired with two subtle blue acoustic click-arcs
    let legendColor = makeColor(0.16, 0.18, 0.22)
    let accentBlue = makeColor(0.11, 0.52, 0.86)

    // Draw bold geometric 'C' (top-left/center vintage IBM-meets-modern legend)
    ctx.saveGState()
    ctx.setStrokeColor(legendColor)
    ctx.setLineWidth(38)
    ctx.setLineCap(.round)
    let cCenter = CGPoint(x: 472, y: 530)
    ctx.addArc(center: cCenter, radius: 92, startAngle: 0.24 * .pi, endAngle: 1.76 * .pi, clockwise: false)
    ctx.strokePath()

    // Two crisp acoustic sound-wave arcs radiating from the right of the key legend
    ctx.setStrokeColor(accentBlue)
    ctx.setLineWidth(24)
    ctx.setLineCap(.round)
    let waveCenter = CGPoint(x: 525, y: 530)
    ctx.addArc(center: waveCenter, radius: 74, startAngle: -0.26 * .pi, endAngle: 0.26 * .pi, clockwise: false)
    ctx.strokePath()

    ctx.setStrokeColor(makeColor(0.11, 0.52, 0.86, 0.62))
    ctx.setLineWidth(22)
    ctx.addArc(center: waveCenter, radius: 126, startAngle: -0.28 * .pi, endAngle: 0.28 * .pi, clockwise: false)
    ctx.strokePath()

    // Subtle tactile homing bar near bottom of keycap dish
    let barRect = CGRect(x: 468, y: 362, width: 88, height: 12)
    ctx.addPath(roundedRectPath(barRect, radius: 6))
    ctx.setFillColor(makeColor(0.56, 0.53, 0.47, 0.55))
    ctx.fillPath()
    ctx.restoreGState()

    // Subtle inner specular border around outer squircle
    ctx.addPath(roundedRectPath(tileRect.insetBy(dx: 2, dy: 2), radius: 183))
    ctx.setStrokeColor(makeColor(1, 1, 1, 0.14))
    ctx.setLineWidth(4)
    ctx.strokePath()

    ctx.restoreGState()
    NSGraphicsContext.restoreGraphicsState()
    return rep
}

let entries: [(name: String, pixels: Int)] = [
    ("icon_16x16.png", 16),
    ("icon_16x16@2x.png", 32),
    ("icon_32x32.png", 32),
    ("icon_32x32@2x.png", 64),
    ("icon_128x128.png", 128),
    ("icon_128x128@2x.png", 256),
    ("icon_256x256.png", 256),
    ("icon_256x256@2x.png", 512),
    ("icon_512x512.png", 512),
    ("icon_512x512@2x.png", 1024)
]

for entry in entries {
    let rep = renderIcon(size: entry.pixels)
    guard let png = rep.representation(using: .png, properties: [:]) else {
        fatalError("Failed to encode \(entry.name)")
    }
    try png.write(to: iconsetURL.appendingPathComponent(entry.name))
    if entry.pixels == 1024, let previewPath {
        try png.write(to: URL(fileURLWithPath: previewPath))
    }
}

let icnsURL = resourcesURL.appendingPathComponent("AppIcon.icns")
let proc = Process()
proc.executableURL = URL(fileURLWithPath: "/usr/bin/iconutil")
proc.arguments = ["-c", "icns", iconsetURL.path, "-o", icnsURL.path]
try proc.run()
proc.waitUntilExit()
guard proc.terminationStatus == 0 else {
    fatalError("iconutil failed with status \(proc.terminationStatus)")
}
print("Generated \(icnsURL.path)")
