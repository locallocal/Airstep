// Render the Airstep symbol directly at each pixel density, without a font dependency.
import AppKit
let out = URL(fileURLWithPath: CommandLine.arguments[1])
func color(_ hex: Int, _ opacity: CGFloat = 1) -> NSColor {
    NSColor(srgbRed: CGFloat(hex >> 16)/255, green: CGFloat((hex >> 8) & 255)/255,
            blue: CGFloat(hex & 255)/255, alpha: opacity)
}
func fill(_ path: NSBezierPath, _ colors: [Int], angle: CGFloat) {
    NSGradient(colors: colors.map { color($0) })!.draw(in: path, angle: angle)
}
func point(_ x: CGFloat, _ y: CGFloat) -> NSPoint { NSPoint(x:x, y:y) }
func render(_ size: Int) -> Data {
    let bmp = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: size, pixelsHigh: size,
        bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
        colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
    NSGraphicsContext.saveGraphicsState()
    NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: bmp)
    let scale = CGFloat(size)/1024
    NSGraphicsContext.current!.cgContext.scaleBy(x:scale, y:scale)
    let bg = NSBezierPath(roundedRect: NSRect(x:96,y:96,width:832,height:832), xRadius:191, yRadius:191)
    NSGraphicsContext.saveGraphicsState()
    let shadow = NSShadow()
    shadow.shadowColor = color(0x061b27, 0.32)
    shadow.shadowBlurRadius = 26
    shadow.shadowOffset = NSSize(width:0,height:-15)
    shadow.set()
    color(0x082e38).setFill()
    bg.fill()
    NSGraphicsContext.restoreGraphicsState()
    fill(bg, [0x093144,0x075e69,0x0c9589], angle:68)
    color(0xc1fff6,0.30).setStroke()
    bg.lineWidth=4
    bg.stroke()
    let left = NSBezierPath()
    left.move(to:point(207,298))
    left.line(to:point(465,755))
    left.curve(to:point(560,755), controlPoint1:point(486,793), controlPoint2:point(539,793))
    left.line(to:point(629,633))
    left.line(to:point(447,310))
    left.curve(to:point(386,275), controlPoint1:point(433,286), controlPoint2:point(419,275))
    left.line(to:point(221,275))
    left.curve(to:point(207,298), controlPoint1:point(208,275), controlPoint2:point(201,286))
    left.close()
    fill(left,[0xbefff1,0xffffff],angle:66)
    let right = NSBezierPath()
    right.move(to:point(503,275))
    right.line(to:point(661,555))
    right.line(to:point(816,296))
    right.curve(to:point(803,275), controlPoint1:point(823,285), controlPoint2:point(817,275))
    right.close()
    fill(right,[0x20d5b6,0x9cffe3],angle:70)
    NSGraphicsContext.restoreGraphicsState()
    return bmp.representation(using:.png,properties:[:])!
}
for points in [16,32,128,256,512] {
    for density in [1,2] {
        let filename = "icon_\(points)x\(points)" + (density == 2 ? "@2x" : "") + ".png"
        try render(points*density).write(to:out.appendingPathComponent(filename))
    }
}
