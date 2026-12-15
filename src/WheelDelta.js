.pragma library

// Shared wheel classification for every PDF scroll surface.
// - Discrete wheel notches (|angleDelta| >= 60) map to whole notchStep units.
// - Pixel-only events (high-resolution touchpads, some Wayland compositors)
//   are scaled by pixelMultiplier and stay smooth.
// - Small angle-only events (high-precision wheels) use the angle proportionally.
function axisDelta(angle, pixel, notchStep, pixelMultiplier) {
    if (Math.abs(angle) >= 60) {
        const notches = Math.max(1, Math.round(Math.abs(angle) / 120.0))
        return (angle < 0 ? -1 : 1) * notches * notchStep
    }
    if (pixel !== 0)
        return pixel * pixelMultiplier
    if (angle !== 0)
        return (angle / 120.0) * notchStep
    return 0
}

function classify(wheel, notchStep, pixelMultiplier) {
    const ay = wheel.angleDelta.y
    const ax = wheel.angleDelta.x
    const py = wheel.pixelDelta.y
    const px = wheel.pixelDelta.x
    return {
        x: axisDelta(ax, px, notchStep, pixelMultiplier),
        y: axisDelta(ay, py, notchStep, pixelMultiplier),
        discreteY: Math.abs(ay) >= 60
    }
}
