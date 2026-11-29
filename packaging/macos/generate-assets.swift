#!/usr/bin/env swift
// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

import AppKit
import CoreGraphics
import Foundation

func createBitmapContext(width: Int, height: Int) -> (NSBitmapImageRep, CGContext) {
    let rep = NSBitmapImageRep(
        bitmapDataPlanes: nil,
        pixelsWide: width,
        pixelsHigh: height,
        bitsPerSample: 8,
        samplesPerPixel: 4,
        hasAlpha: true,
        isPlanar: false,
        colorSpaceName: .deviceRGB,
        bytesPerRow: 0,
        bitsPerPixel: 0
    )!
    let ctx = NSGraphicsContext(bitmapImageRep: rep)!.cgContext
    ctx.setAllowsAntialiasing(true)
    ctx.setShouldAntialias(true)
    ctx.interpolationQuality = .high
    return (rep, ctx)
}

func savePNG(_ rep: NSBitmapImageRep, to path: String) {
    let data = rep.representation(using: .png, properties: [:])!
    try! data.write(to: URL(fileURLWithPath: path))
}

func drawSquircleBackground(in ctx: CGContext, size: CGFloat, topColor: CGColor, bottomColor: CGColor) {
    // Apple macOS HIG icon grid: 824x824 centered on 1024x1024 canvas, corner radius ~185
    let inset = size * (100.0 / 1024.0)
    let rect = CGRect(x: inset, y: inset, width: size - inset * 2, height: size - inset * 2)
    let radius = rect.width * 0.2237
    let squircle = CGPath(roundedRect: rect, cornerWidth: radius, cornerHeight: radius, transform: nil)

    // Soft macOS drop shadow
    ctx.saveGState()
    ctx.setShadow(offset: CGSize(width: 0, height: -size * 0.018), blur: size * 0.032, color: CGColor(red: 0, green: 0, blue: 0, alpha: 0.28))
    ctx.setFillColor(bottomColor)
    ctx.addPath(squircle)
    ctx.fillPath()
    ctx.restoreGState()

    // Gradient fill
    ctx.saveGState()
    ctx.addPath(squircle)
    ctx.clip()
    let colors = [topColor, bottomColor] as CFArray
    let grad = CGGradient(colorsSpace: CGColorSpaceCreateDeviceRGB(), colors: colors, locations: [0.0, 1.0])!
    ctx.drawLinearGradient(grad, start: CGPoint(x: rect.minX, y: rect.maxY), end: CGPoint(x: rect.maxX, y: rect.minY), options: [])

    // Subtle top glossy highlight
    let highlightGrad = CGGradient(
        colorsSpace: CGColorSpaceCreateDeviceRGB(),
        colors: [CGColor(red: 1, green: 1, blue: 1, alpha: 0.22), CGColor(red: 1, green: 1, blue: 1, alpha: 0.0)] as CFArray,
        locations: [0.0, 1.0]
    )!
    ctx.drawLinearGradient(
        highlightGrad,
        start: CGPoint(x: rect.midX, y: rect.maxY),
        end: CGPoint(x: rect.midX, y: rect.midY),
        options: []
    )

    // Subtle inner rim stroke
    ctx.setStrokeColor(CGColor(red: 1, green: 1, blue: 1, alpha: 0.22))
    ctx.setLineWidth(size * 0.006)
    ctx.addPath(squircle)
    ctx.strokePath()
    ctx.restoreGState()
}

func drawVeyonEye(in ctx: CGContext, center: CGPoint, radius: CGFloat, ringColor: CGColor, pupilBgColor: CGColor) {
    // Outer ring
    let strokeWidth = radius * 0.145
    let innerR = radius - strokeWidth

    ctx.saveGState()
    ctx.setFillColor(ringColor)
    // Draw ring using even-odd rule
    let ringPath = CGMutablePath()
    ringPath.addEllipse(in: CGRect(x: center.x - radius, y: center.y - radius, width: radius * 2, height: radius * 2))
    ringPath.addEllipse(in: CGRect(x: center.x - innerR, y: center.y - innerR, width: innerR * 2, height: innerR * 2))
    ctx.addPath(ringPath)
    ctx.fillPath(using: .evenOdd)

    // Smooth Veyon almond eye shape inside the ring
    let eyeHalfW = innerR * 1.02
    let eyeCtrlY = innerR * 0.62
    let eyePath = CGMutablePath()
    eyePath.move(to: CGPoint(x: center.x - eyeHalfW, y: center.y))
    eyePath.addQuadCurve(to: CGPoint(x: center.x + eyeHalfW, y: center.y), control: CGPoint(x: center.x, y: center.y + eyeCtrlY))
    eyePath.addQuadCurve(to: CGPoint(x: center.x - eyeHalfW, y: center.y), control: CGPoint(x: center.x, y: center.y - eyeCtrlY))
    eyePath.closeSubpath()

    // Clip eye strictly inside the outer circle
    let clipCircle = CGPath(ellipseIn: CGRect(x: center.x - radius + 1, y: center.y - radius + 1, width: (radius - 1) * 2, height: (radius - 1) * 2), transform: nil)
    ctx.addPath(clipCircle)
    ctx.clip()

    ctx.setFillColor(ringColor)
    ctx.addPath(eyePath)
    ctx.fillPath()

    // Pupil dot in center
    let pupilR = radius * 0.185
    ctx.setFillColor(pupilBgColor)
    ctx.fillEllipse(in: CGRect(x: center.x - pupilR, y: center.y - pupilR, width: pupilR * 2, height: pupilR * 2))
    ctx.restoreGState()
}

func generateMasterIcon(to path: String) {
    let size: CGFloat = 1024
    let (rep, ctx) = createBitmapContext(width: Int(size), height: Int(size))

    let topBlue = CGColor(red: 0.04, green: 0.68, blue: 0.89, alpha: 1.0)    // #0AAEE3
    let botBlue = CGColor(red: 0.00, green: 0.44, blue: 0.68, alpha: 1.0)    // #0070AD
    let midBlue = CGColor(red: 0.02, green: 0.56, blue: 0.78, alpha: 1.0)

    drawSquircleBackground(in: ctx, size: size, topColor: topBlue, bottomColor: botBlue)

    // Soft shadow under emblem
    ctx.saveGState()
    ctx.setShadow(offset: CGSize(width: 0, height: -10), blur: 24, color: CGColor(red: 0, green: 0.15, blue: 0.3, alpha: 0.32))
    drawVeyonEye(
        in: ctx,
        center: CGPoint(x: size / 2, y: size / 2),
        radius: 270,
        ringColor: CGColor(red: 1, green: 1, blue: 1, alpha: 1),
        pupilBgColor: midBlue
    )
    ctx.restoreGState()

    savePNG(rep, to: path)
}

func generateConfiguratorIcon(to path: String) {
    let size: CGFloat = 1024
    let (rep, ctx) = createBitmapContext(width: Int(size), height: Int(size))

    let topSlate = CGColor(red: 0.30, green: 0.36, blue: 0.44, alpha: 1.0)   // #4D5C70
    let botSlate = CGColor(red: 0.13, green: 0.17, blue: 0.23, alpha: 1.0)   // #212B3B
    let cyanAccent = CGColor(red: 0.05, green: 0.69, blue: 0.90, alpha: 1.0) // #0DB0E6
    let white = CGColor(red: 1, green: 1, blue: 1, alpha: 1)

    drawSquircleBackground(in: ctx, size: size, topColor: topSlate, bottomColor: botSlate)

    ctx.saveGState()
    ctx.setShadow(offset: CGSize(width: 0, height: -8), blur: 18, color: CGColor(red: 0, green: 0, blue: 0, alpha: 0.35))

    // Top slider track (CoreGraphics y=0 is bottom)
    let trackLeft: CGFloat = 232
    let trackWidth: CGFloat = 560
    let trackHeight: CGFloat = 44
    let topTrackY: CGFloat = 626
    let botTrackY: CGFloat = 354

    let topTrack = CGPath(roundedRect: CGRect(x: trackLeft, y: topTrackY - trackHeight / 2, width: trackWidth, height: trackHeight), cornerWidth: trackHeight / 2, cornerHeight: trackHeight / 2, transform: nil)
    ctx.setFillColor(CGColor(red: 1, green: 1, blue: 1, alpha: 0.85))
    ctx.addPath(topTrack)
    ctx.fillPath()

    // Top slider knob (Veyon cyan accent)
    let knobR: CGFloat = 78
    let knobCenter = CGPoint(x: 610, y: topTrackY)
    ctx.setFillColor(cyanAccent)
    ctx.fillEllipse(in: CGRect(x: knobCenter.x - knobR, y: knobCenter.y - knobR, width: knobR * 2, height: knobR * 2))
    ctx.setStrokeColor(white)
    ctx.setLineWidth(14)
    ctx.strokeEllipse(in: CGRect(x: knobCenter.x - knobR + 7, y: knobCenter.y - knobR + 7, width: (knobR - 7) * 2, height: (knobR - 7) * 2))

    // Bottom slider track (starts cleanly at right edge of the Veyon Eye ring)
    let botTrackLeft: CGFloat = 488
    let botTrackWidth: CGFloat = 304
    let botTrack = CGPath(roundedRect: CGRect(x: botTrackLeft, y: botTrackY - trackHeight / 2, width: botTrackWidth, height: trackHeight), cornerWidth: trackHeight / 2, cornerHeight: trackHeight / 2, transform: nil)
    ctx.setFillColor(CGColor(red: 1, green: 1, blue: 1, alpha: 0.85))
    ctx.addPath(botTrack)
    ctx.fillPath()

    // Bottom Veyon Eye knob
    drawVeyonEye(
        in: ctx,
        center: CGPoint(x: 360, y: botTrackY),
        radius: 128,
        ringColor: white,
        pupilBgColor: botSlate
    )

    ctx.restoreGState()

    savePNG(rep, to: path)
}

func generateSplashScreen(to path2x: String, to1x path1x: String) {
    let w: CGFloat = 1280
    let h: CGFloat = 640
    let (rep, ctx) = createBitmapContext(width: Int(w), height: Int(h))

    // Pure white crisp background
    ctx.setFillColor(CGColor(red: 1, green: 1, blue: 1, alpha: 1))
    ctx.fill(CGRect(x: 0, y: 0, width: w, height: h))

    // Veyon signature cyan-blue top & bottom bars
    let barColor = CGColor(red: 0.00, green: 0.56, blue: 0.75, alpha: 1.0) // #008FBF
    let topBarH: CGFloat = 32
    let botBarH: CGFloat = 60
    ctx.setFillColor(barColor)
    ctx.fill(CGRect(x: 0, y: h - topBarH, width: w, height: topBarH))
    ctx.fill(CGRect(x: 0, y: 0, width: w, height: botBarH))

    // Center "Vey [EYE] n 4" wordmark drawn cleanly in CoreText / NSString
    let nsCtx = NSGraphicsContext(cgContext: ctx, flipped: false)
    NSGraphicsContext.saveGraphicsState()
    NSGraphicsContext.current = nsCtx

    let darkGray = NSColor(calibratedRed: 0.31, green: 0.33, blue: 0.36, alpha: 1.0)
    let wordFont = NSFont.systemFont(ofSize: 168, weight: .ultraLight)
    let attrs: [NSAttributedString.Key: Any] = [
        .font: wordFont,
        .foregroundColor: darkGray
    ]

    let leftText = NSAttributedString(string: "Vey", attributes: attrs)
    let rightText = NSAttributedString(string: "n 4", attributes: attrs)
    let leftSize = leftText.size()
    let rightSize = rightText.size()
    let eyeDiameter: CGFloat = 112
    let gap: CGFloat = 10
    let totalW = leftSize.width + gap + eyeDiameter + gap + rightSize.width
    let startX = (w - totalW) / 2.0
    let textY = (h - leftSize.height) / 2.0 + 18

    leftText.draw(at: NSPoint(x: startX, y: textY))
    rightText.draw(at: NSPoint(x: startX + leftSize.width + gap + eyeDiameter + gap, y: textY))

    // Draw vector Veyon eye aligned optically with lowercase x-height
    let eyeCenter = CGPoint(
        x: startX + leftSize.width + gap + eyeDiameter / 2.0,
        y: textY + leftSize.height * 0.43
    )
    drawVeyonEye(
        in: ctx,
        center: eyeCenter,
        radius: eyeDiameter / 2.0,
        ringColor: CGColor(red: 0.31, green: 0.33, blue: 0.36, alpha: 1.0),
        pupilBgColor: CGColor(red: 1, green: 1, blue: 1, alpha: 1)
    )

    // Subtitle under wordmark
    let subFont = NSFont.systemFont(ofSize: 26, weight: .regular)
    let subAttrs: [NSAttributedString.Key: Any] = [
        .font: subFont,
        .foregroundColor: NSColor(calibratedRed: 0.45, green: 0.48, blue: 0.52, alpha: 1.0)
    ]
    let subStr = NSAttributedString(string: "Virtual Eye On Networks  •  macOS", attributes: subAttrs)
    let subSize = subStr.size()
    subStr.draw(at: NSPoint(x: (w - subSize.width) / 2.0, y: textY - 46))

    // Footer text with generous padding so nothing ever clips!
    let footFont = NSFont.systemFont(ofSize: 22, weight: .regular)
    let footAttrs: [NSAttributedString.Key: Any] = [
        .font: footFont,
        .foregroundColor: NSColor(calibratedRed: 1, green: 1, blue: 1, alpha: 0.94)
    ]
    let copyStr = NSAttributedString(string: "Copyright © 2004–2026 Veyon Solutions", attributes: footAttrs)
    let urlStr = NSAttributedString(string: "veyon.io", attributes: footAttrs)
    let footY = (botBarH - copyStr.size().height) / 2.0 + 3.0
    copyStr.draw(at: NSPoint(x: 28, y: footY))
    urlStr.draw(at: NSPoint(x: w - urlStr.size().width - 28, y: footY))

    NSGraphicsContext.restoreGraphicsState()

    savePNG(rep, to: path2x)

    // Downsample cleanly to 1x (640x320)
    let (rep1x, ctx1x) = createBitmapContext(width: 640, height: 320)
    if let cgImg = rep.cgImage {
        ctx1x.draw(cgImg, in: CGRect(x: 0, y: 0, width: 640, height: 320))
    }
    savePNG(rep1x, to: path1x)
}

func generateDmgBackground(to path2x: String, to1x path1x: String, version: String) {
    // 660x420 logical (1320x840 @2x Retina)
    let w: CGFloat = 1320
    let h: CGFloat = 840
    let (rep, ctx) = createBitmapContext(width: Int(w), height: Int(h))

    // Soft clean light macOS installer gradient
    let topBg = CGColor(red: 0.96, green: 0.97, blue: 0.99, alpha: 1.0)
    let botBg = CGColor(red: 0.90, green: 0.93, blue: 0.96, alpha: 1.0)
    let grad = CGGradient(colorsSpace: CGColorSpaceCreateDeviceRGB(), colors: [topBg, botBg] as CFArray, locations: [0.0, 1.0])!
    ctx.drawLinearGradient(grad, start: CGPoint(x: 0, y: h), end: CGPoint(x: 0, y: 0), options: [])

    // Top accent strip
    let accentBlue = CGColor(red: 0.00, green: 0.56, blue: 0.78, alpha: 1.0)
    ctx.setFillColor(accentBlue)
    ctx.fill(CGRect(x: 0, y: h - 12, width: w, height: 12))

    // Clean title & instruction
    let nsCtx = NSGraphicsContext(cgContext: ctx, flipped: false)
    NSGraphicsContext.saveGraphicsState()
    NSGraphicsContext.current = nsCtx

    let titleAttrs: [NSAttributedString.Key: Any] = [
        .font: NSFont.systemFont(ofSize: 44, weight: .semibold),
        .foregroundColor: NSColor(calibratedRed: 0.12, green: 0.16, blue: 0.22, alpha: 1.0)
    ]
    let subAttrs: [NSAttributedString.Key: Any] = [
        .font: NSFont.systemFont(ofSize: 26, weight: .regular),
        .foregroundColor: NSColor(calibratedRed: 0.35, green: 0.40, blue: 0.48, alpha: 1.0)
    ]

    let title = NSAttributedString(string: "Veyon \(version) for macOS", attributes: titleAttrs)
    let sub = NSAttributedString(string: "Перетащите приложения в Applications  •  Drag apps to Applications", attributes: subAttrs)
    title.draw(at: NSPoint(x: (w - title.size().width) / 2.0, y: h - 102))
    sub.draw(at: NSPoint(x: (w - sub.size().width) / 2.0, y: h - 148))

    // Subtle rounded drop zone cards for visual clarity (660x420 logical -> 1320x840 @2x)
    // Left card holds Veyon Master + Veyon Configurator side-by-side; right card holds Applications
    let leftCard = CGPath(roundedRect: CGRect(x: 68, y: 120, width: 610, height: 500), cornerWidth: 36, cornerHeight: 36, transform: nil)
    let rightCard = CGPath(roundedRect: CGRect(x: 862, y: 120, width: 390, height: 500), cornerWidth: 36, cornerHeight: 36, transform: nil)
    ctx.setFillColor(CGColor(red: 1, green: 1, blue: 1, alpha: 0.70))
    ctx.addPath(leftCard)
    ctx.fillPath()
    ctx.addPath(rightCard)
    ctx.fillPath()
    ctx.setStrokeColor(CGColor(red: 0.0, green: 0.56, blue: 0.78, alpha: 0.22))
    ctx.setLineWidth(3)
    ctx.addPath(leftCard)
    ctx.strokePath()
    ctx.addPath(rightCard)
    ctx.strokePath()

    // Crisp arrow centered vertically with the icons (y = 370 in CG coords = 235 logical from top)
    let arrowY: CGFloat = 370
    let arrowStartX: CGFloat = 716
    let arrowEndX: CGFloat = 824
    ctx.setStrokeColor(accentBlue)
    ctx.setLineWidth(12)
    ctx.setLineCap(.round)
    ctx.setLineJoin(.round)
    ctx.move(to: CGPoint(x: arrowStartX, y: arrowY))
    ctx.addLine(to: CGPoint(x: arrowEndX, y: arrowY))
    ctx.move(to: CGPoint(x: arrowEndX - 30, y: arrowY + 28))
    ctx.addLine(to: CGPoint(x: arrowEndX, y: arrowY))
    ctx.addLine(to: CGPoint(x: arrowEndX - 30, y: arrowY - 28))
    ctx.strokePath()

    NSGraphicsContext.restoreGraphicsState()

    savePNG(rep, to: path2x)

    let (rep1x, ctx1x) = createBitmapContext(width: 660, height: 420)
    if let cgImg = rep.cgImage {
        ctx1x.draw(cgImg, in: CGRect(x: 0, y: 0, width: 660, height: 420))
    }
    savePNG(rep1x, to: path1x)
}

func generateMacOsSplash(to path2x: String, dark: Bool, version: String) {
    // 1240x700 canvas @2x (620x350 logical) with soft drop shadow around a 1120x580 rounded card
    let canvasW: CGFloat = 1240
    let canvasH: CGFloat = 700
    let (rep, ctx) = createBitmapContext(width: Int(canvasW), height: Int(canvasH))

    let padX: CGFloat = 60
    let padY: CGFloat = 60
    let cardRect = CGRect(x: padX, y: padY, width: canvasW - padX * 2, height: canvasH - padY * 2)
    let cardRadius: CGFloat = 44
    let cardPath = CGPath(roundedRect: cardRect, cornerWidth: cardRadius, cornerHeight: cardRadius, transform: nil)

    // Soft macOS floating window shadow
    ctx.saveGState()
    ctx.setShadow(
        offset: CGSize(width: 0, height: -18),
        blur: 42,
        color: CGColor(red: 0, green: 0, blue: 0, alpha: dark ? 0.55 : 0.24)
    )
    ctx.setFillColor(dark ? CGColor(red: 0.10, green: 0.12, blue: 0.15, alpha: 1.0)
                          : CGColor(red: 1.0, green: 1.0, blue: 1.0, alpha: 1.0))
    ctx.addPath(cardPath)
    ctx.fillPath()
    ctx.restoreGState()

    // Card surface gradient + subtle ambient radial cyan glow behind the logo
    ctx.saveGState()
    ctx.addPath(cardPath)
    ctx.clip()

    let topBg = dark ? CGColor(red: 0.14, green: 0.16, blue: 0.20, alpha: 1.0)
                     : CGColor(red: 1.00, green: 1.00, blue: 1.00, alpha: 1.0)
    let botBg = dark ? CGColor(red: 0.09, green: 0.11, blue: 0.14, alpha: 1.0)
                     : CGColor(red: 0.94, green: 0.96, blue: 0.99, alpha: 1.0)
    let bgGrad = CGGradient(colorsSpace: CGColorSpaceCreateDeviceRGB(), colors: [topBg, botBg] as CFArray, locations: [0.0, 1.0])!
    ctx.drawLinearGradient(bgGrad, start: CGPoint(x: cardRect.minX, y: cardRect.maxY), end: CGPoint(x: cardRect.maxX, y: cardRect.minY), options: [])

    // Subtle ambient cyan glow on the left behind icon
    let glowCenter = CGPoint(x: cardRect.minX + 250, y: cardRect.midY + 25)
    let glowGrad = CGGradient(
        colorsSpace: CGColorSpaceCreateDeviceRGB(),
        colors: [
            CGColor(red: 0.05, green: 0.65, blue: 0.91, alpha: dark ? 0.26 : 0.15),
            CGColor(red: 0.05, green: 0.65, blue: 0.91, alpha: 0.0)
        ] as CFArray,
        locations: [0.0, 1.0]
    )!
    ctx.drawRadialGradient(glowGrad, startCenter: glowCenter, startRadius: 10, endCenter: glowCenter, endRadius: 340, options: [])

    // Top subtle accent hairline bar
    let accentGrad = CGGradient(
        colorsSpace: CGColorSpaceCreateDeviceRGB(),
        colors: [
            CGColor(red: 0.04, green: 0.68, blue: 0.89, alpha: 1.0),
            CGColor(red: 0.22, green: 0.74, blue: 0.97, alpha: 1.0),
            CGColor(red: 0.01, green: 0.52, blue: 0.78, alpha: 1.0)
        ] as CFArray,
        locations: [0.0, 0.5, 1.0]
    )!
    ctx.saveGState()
    ctx.clip(to: CGRect(x: cardRect.minX, y: cardRect.maxY - 8, width: cardRect.width, height: 8))
    ctx.drawLinearGradient(accentGrad, start: CGPoint(x: cardRect.minX, y: 0), end: CGPoint(x: cardRect.maxX, y: 0), options: [])
    ctx.restoreGState()

    // Draw our macOS squircle Veyon Master icon on the left side of the card
    let iconSize: CGFloat = 240
    let iconRect = CGRect(x: cardRect.minX + 120, y: cardRect.midY - iconSize / 2 + 24, width: iconSize, height: iconSize)
    let iconRadius = iconSize * 0.2237
    let iconPath = CGPath(roundedRect: iconRect, cornerWidth: iconRadius, cornerHeight: iconRadius, transform: nil)

    ctx.saveGState()
    ctx.setShadow(offset: CGSize(width: 0, height: -10), blur: 28, color: CGColor(red: 0.0, green: 0.35, blue: 0.55, alpha: 0.40))
    ctx.setFillColor(CGColor(red: 0.00, green: 0.44, blue: 0.68, alpha: 1.0))
    ctx.addPath(iconPath)
    ctx.fillPath()
    ctx.restoreGState()

    ctx.saveGState()
    ctx.addPath(iconPath)
    ctx.clip()
    let iconGrad = CGGradient(
        colorsSpace: CGColorSpaceCreateDeviceRGB(),
        colors: [
            CGColor(red: 0.05, green: 0.70, blue: 0.92, alpha: 1.0),
            CGColor(red: 0.00, green: 0.44, blue: 0.69, alpha: 1.0)
        ] as CFArray,
        locations: [0.0, 1.0]
    )!
    ctx.drawLinearGradient(iconGrad, start: CGPoint(x: iconRect.minX, y: iconRect.maxY), end: CGPoint(x: iconRect.maxX, y: iconRect.minY), options: [])
    drawVeyonEye(
        in: ctx,
        center: CGPoint(x: iconRect.midX, y: iconRect.midY),
        radius: iconSize * 0.33,
        ringColor: CGColor(red: 1, green: 1, blue: 1, alpha: 1),
        pupilBgColor: CGColor(red: 0.02, green: 0.56, blue: 0.80, alpha: 1.0)
    )
    ctx.restoreGState()

    // Crisp Apple SF Pro typography on the right
    let nsCtx = NSGraphicsContext(cgContext: ctx, flipped: false)
    NSGraphicsContext.saveGraphicsState()
    NSGraphicsContext.current = nsCtx

    let textX = iconRect.maxX + 64
    let primaryColor = dark ? NSColor(calibratedRed: 0.95, green: 0.96, blue: 0.98, alpha: 1.0)
                            : NSColor(calibratedRed: 0.10, green: 0.13, blue: 0.18, alpha: 1.0)
    let secondaryColor = dark ? NSColor(calibratedRed: 0.62, green: 0.67, blue: 0.74, alpha: 1.0)
                              : NSColor(calibratedRed: 0.38, green: 0.44, blue: 0.52, alpha: 1.0)
    let mutedColor = dark ? NSColor(calibratedRed: 0.47, green: 0.52, blue: 0.59, alpha: 1.0)
                          : NSColor(calibratedRed: 0.48, green: 0.53, blue: 0.60, alpha: 1.0)

    let titleStr = NSAttributedString(string: "Veyon", attributes: [
        .font: NSFont.systemFont(ofSize: 96, weight: .semibold),
        .foregroundColor: primaryColor
    ])
    let titleY = cardRect.midY + 26
    titleStr.draw(at: NSPoint(x: textX, y: titleY))

    // Modern pill badge "macOS" next to "Veyon"
    let badgeText = NSAttributedString(string: "macOS", attributes: [
        .font: NSFont.systemFont(ofSize: 28, weight: .semibold),
        .foregroundColor: NSColor(calibratedRed: 0.22, green: 0.78, blue: 0.98, alpha: 1.0)
    ])
    let badgeSize = badgeText.size()
    let badgeRect = CGRect(x: textX + titleStr.size().width + 22, y: titleY + 34, width: badgeSize.width + 36, height: badgeSize.height + 16)
    let badgePath = CGPath(roundedRect: badgeRect, cornerWidth: badgeRect.height / 2, cornerHeight: badgeRect.height / 2, transform: nil)
    ctx.setFillColor(CGColor(red: 0.05, green: 0.65, blue: 0.91, alpha: dark ? 0.20 : 0.14))
    ctx.addPath(badgePath)
    ctx.fillPath()
    ctx.setStrokeColor(CGColor(red: 0.05, green: 0.65, blue: 0.91, alpha: 0.45))
    ctx.setLineWidth(2)
    ctx.addPath(badgePath)
    ctx.strokePath()
    badgeText.draw(at: NSPoint(x: badgeRect.minX + 18, y: badgeRect.minY + 8))

    // Subtitle & version
    let subStr = NSAttributedString(string: "Classroom Management  •  v\(version)", attributes: [
        .font: NSFont.systemFont(ofSize: 30, weight: .regular),
        .foregroundColor: secondaryColor
    ])
    subStr.draw(at: NSPoint(x: textX + 2, y: titleY - 46))

    let loadingStr = NSAttributedString(string: "Starting Veyon Master...", attributes: [
        .font: NSFont.systemFont(ofSize: 23, weight: .medium),
        .foregroundColor: NSColor(calibratedRed: 0.14, green: 0.68, blue: 0.90, alpha: 1.0)
    ])
    loadingStr.draw(at: NSPoint(x: textX + 2, y: titleY - 96))

    // Subtle divider + footer attribution (clean GPLv2+ & trademark attribution)
    let footerBarH: CGFloat = 76
    ctx.setStrokeColor(dark ? CGColor(red: 1, green: 1, blue: 1, alpha: 0.08)
                            : CGColor(red: 0, green: 0, blue: 0, alpha: 0.08))
    ctx.setLineWidth(2)
    ctx.move(to: CGPoint(x: cardRect.minX + 44, y: cardRect.minY + footerBarH))
    ctx.addLine(to: CGPoint(x: cardRect.maxX - 44, y: cardRect.minY + footerBarH))
    ctx.strokePath()

    let footLeft = NSAttributedString(string: "Community macOS Port  •  Based on Veyon (© Veyon Solutions, GPLv2+)", attributes: [
        .font: NSFont.systemFont(ofSize: 21, weight: .regular),
        .foregroundColor: mutedColor
    ])
    let footRight = NSAttributedString(string: "veyon.io", attributes: [
        .font: NSFont.systemFont(ofSize: 21, weight: .medium),
        .foregroundColor: mutedColor
    ])
    let footY = cardRect.minY + (footerBarH - footLeft.size().height) / 2.0
    footLeft.draw(at: NSPoint(x: cardRect.minX + 44, y: footY))
    footRight.draw(at: NSPoint(x: cardRect.maxX - footRight.size().width - 44, y: footY))

    NSGraphicsContext.restoreGraphicsState()

    // Crisp outer glass border
    ctx.setStrokeColor(dark ? CGColor(red: 1, green: 1, blue: 1, alpha: 0.14)
                            : CGColor(red: 0, green: 0, blue: 0, alpha: 0.10))
    ctx.setLineWidth(2)
    ctx.addPath(cardPath)
    ctx.strokePath()
    ctx.restoreGState()

    savePNG(rep, to: path2x)
}

// Entrypoint
let args = CommandLine.arguments
let outDir = args.count > 1 ? args[1] : "."
let version = args.count > 2 ? args[2] : "4.11.6"

try! FileManager.default.createDirectory(atPath: outDir, withIntermediateDirectories: true)

generateMasterIcon(to: "\(outDir)/VeyonMaster.png")
generateConfiguratorIcon(to: "\(outDir)/VeyonConfigurator.png")
generateSplashScreen(to: "\(outDir)/splash@2x.png", to1x: "\(outDir)/splash.png")
generateMacOsSplash(to: "\(outDir)/splash-macos-dark@2x.png", dark: true, version: version)
generateMacOsSplash(to: "\(outDir)/splash-macos-light@2x.png", dark: false, version: version)
generateDmgBackground(to: "\(outDir)/dmg-bg@2x.png", to1x: "\(outDir)/dmg-bg.png", version: version)

print("Generated macOS icons, Retina splash screens, and DMG background in \(outDir)")
