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
    shadow.shadowColor = color(0x000000, 0.35)
    shadow.shadowBlurRadius = 24*scale
    shadow.shadowOffset = NSSize(width:0,height:-14*scale)
    shadow.set()
    color(0x111318).setFill()
    bg.fill()
    NSGraphicsContext.restoreGraphicsState()
    fill(bg, [0x111318,0x1b1e25,0x272b33], angle:72)
    color(0xf2f4f8,0.24).setStroke()
    bg.lineWidth=5
    bg.stroke()
    let steel = NSBezierPath()
    steel.move(to:point(358,229))
    for p in [point(358,339),point(490,339),point(490,471),point(622,471),
              point(622,626),point(756,626),point(756,229)] { steel.line(to:p) }
    steel.close()
    steel.lineJoinStyle = .round
    steel.lineWidth = 24
    color(0x40444e).setStroke()
    steel.stroke()
    fill(steel,[0x40444e,0x515663],angle:66)
    func tile(_ x:CGFloat, _ y:CGFloat, _ length:CGFloat, _ r:CGFloat) -> NSBezierPath {
        NSBezierPath(roundedRect:NSRect(x:x,y:y,width:length,height:length),xRadius:r,yRadius:r)
    }
    let path=NSBezierPath()
    for i in 0..<3 {
        let start=CGFloat(215+i*142)
        path.append(tile(start,start,162,30))
        if i<2 { path.append(tile(start+105,start+105,100,18)) }
    }
    fill(path,[0xd3d8e0,0xf2f4f8,0xffffff],angle:60)
    shadow.shadowColor = color(0xff542e,0.94)
    shadow.shadowOffset = .zero
    shadow.shadowBlurRadius = 62*scale
    shadow.set()
    color(0xff542e).setFill()
    NSBezierPath(ovalIn:NSRect(x:675,y:675,width:145,height:145)).fill()
    NSGraphicsContext.restoreGraphicsState()
    return bmp.representation(using:.png,properties:[:])!
}
for points in [16,32,128,256,512] {
    for density in [1,2] {
        let filename = "icon_\(points)x\(points)" + (density == 2 ? "@2x" : "") + ".png"
        try render(points*density).write(to:out.appendingPathComponent(filename))
    }
}
