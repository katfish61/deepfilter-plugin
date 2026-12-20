// Offline test of the DeepFilter Denoise AU: noisy speech in, measures noise removed and dry alignment.
// Build: swiftc -O render.swift -o render   Run from tools/: ./render [sample rate, default 48000]
// (needs out/speech.wav, mono; it is converted to the test rate)
import AVFoundation
import AudioToolbox

let Ri = CommandLine.arguments.count > 1 ? Int(CommandLine.arguments[1])! : 48000
let R = Double(Ri)
let tag = Ri == 48000 ? "" : "-\(Ri)"

func load(_ path: String) -> [Float] {
    let f = try! AVAudioFile(forReading: URL(fileURLWithPath: path))
    let b = AVAudioPCMBuffer(pcmFormat: f.processingFormat, frameCapacity: AVAudioFrameCount(f.length))!
    try! f.read(into: b)
    if f.processingFormat.sampleRate == R { return Array(UnsafeBufferPointer(start: b.floatChannelData![0], count: Int(b.frameLength))) }
    let to = AVAudioFormat(standardFormatWithSampleRate: R, channels: 1)!
    let conv = AVAudioConverter(from: f.processingFormat, to: to)!
    conv.sampleRateConverterQuality = .max
    let ob = AVAudioPCMBuffer(pcmFormat: to, frameCapacity: AVAudioFrameCount(Double(b.frameLength) * R / f.processingFormat.sampleRate) + 4096)!
    var given = false
    _ = conv.convert(to: ob, error: nil) { _, st in
        if given { st.pointee = .endOfStream; return nil }
        given = true; st.pointee = .haveData; return b
    }
    return Array(UnsafeBufferPointer(start: ob.floatChannelData![0], count: Int(ob.frameLength)))
}
func save(_ x: [Float], _ path: String) {
    let fmt = AVAudioFormat(standardFormatWithSampleRate: R, channels: 1)!
    let b = AVAudioPCMBuffer(pcmFormat: fmt, frameCapacity: AVAudioFrameCount(x.count))!
    b.frameLength = AVAudioFrameCount(x.count)
    for i in 0..<x.count { b.floatChannelData![0][i] = x[i] }
    let f = try! AVAudioFile(forWriting: URL(fileURLWithPath: path),
                             settings: [AVFormatIDKey: kAudioFormatLinearPCM, AVSampleRateKey: R, AVNumberOfChannelsKey: 1,
                                        AVLinearPCMBitDepthKey: 24, AVLinearPCMIsFloatKey: false])
    try! f.write(from: b)
}
func rmsDb(_ x: [Float], _ a: Int, _ b: Int) -> Double {
    var s = 0.0
    for i in a..<b { s += Double(x[i] * x[i]) }
    return 10 * log10(s / Double(b - a) + 1e-20)
}
func corr(_ x: [Float], _ y: [Float], _ a: Int, _ b: Int) -> Double {
    var xy = 0.0, xx = 0.0, yy = 0.0
    for i in a..<b { xy += Double(x[i] * y[i]); xx += Double(x[i] * x[i]); yy += Double(y[i] * y[i]) }
    return xy / sqrt(xx * yy)
}

// test signal: 1 s of noise only, then speech (peak -12 dBFS), then 1 s more; noise = hiss + rumble + 120 Hz hum
var speech = load("out/speech.wav")
let pk = speech.map { abs($0) }.max()!
speech = speech.map { $0 / pk * 0.25 }
let n = Ri + speech.count + Ri, s0 = Ri, s1 = Ri + speech.count
var clean = [Float](repeating: 0, count: n), noise = [Float](repeating: 0, count: n)
var seed: UInt32 = 1
var lp: Float = 0
for i in 0..<n {
    seed = seed &* 1664525 &+ 1013904223
    let w = Float(seed >> 8) / Float(1 << 24) * 2 - 1
    lp = 0.97 * lp + 0.03 * w
    let t = Float(i) / Float(R)
    noise[i] = 0.01 * w + 0.12 * lp + 0.006 * (sin(2 * .pi * 120 * t) + 0.5 * sin(2 * .pi * 240 * t) + 0.3 * sin(2 * .pi * 360 * t))
    if i >= s0 && i < s1 { clean[i] = speech[i - s0] }
}
let noisy = (0..<n).map { clean[$0] + noise[$0] }
save(noisy, "out/noisy\(tag).wav")

func render(_ input: [Float], params: [String: Float]) -> (out: [Float], latency: Int) {
    let desc = AudioComponentDescription(componentType: kAudioUnitType_Effect, componentSubType: 0x44666e33 /* Dfn3 */,
                                         componentManufacturer: 0x4b746e79 /* Ktny */, componentFlags: 0, componentFlagsMask: 0)
    var unit: AVAudioUnit?
    let sem = DispatchSemaphore(value: 0)
    AVAudioUnit.instantiate(with: desc, options: []) { u, e in
        unit = u
        if let e { print("instantiate error:", e) }
        sem.signal()
    }
    sem.wait()
    let au = unit!
    let engine = AVAudioEngine()
    let fmt = AVAudioFormat(standardFormatWithSampleRate: R, channels: 1)!
    try! engine.enableManualRenderingMode(.offline, format: fmt, maximumFrameCount: 512)
    let player = AVAudioPlayerNode()
    engine.attach(player)
    engine.attach(au)
    engine.connect(player, to: au, format: fmt)
    engine.connect(au, to: engine.mainMixerNode, format: fmt)
    for p in au.auAudioUnit.parameterTree!.allParameters {
        if let v = params[p.displayName] { p.value = v }
    }
    try! engine.start()
    let inb = AVAudioPCMBuffer(pcmFormat: fmt, frameCapacity: AVAudioFrameCount(input.count))!
    inb.frameLength = AVAudioFrameCount(input.count)
    for i in 0..<input.count { inb.floatChannelData![0][i] = input[i] }
    player.scheduleBuffer(inb)
    player.play()
    var out = [Float]()
    let ob = AVAudioPCMBuffer(pcmFormat: engine.manualRenderingFormat, frameCapacity: 512)!
    while out.count < input.count {
        _ = try! engine.renderOffline(512, to: ob)
        out += Array(UnsafeBufferPointer(start: ob.floatChannelData![0], count: Int(ob.frameLength)))
    }
    let lat = Int((au.auAudioUnit.latency * R).rounded())
    engine.stop()
    return (Array(out.prefix(input.count)), lat)
}

// 1) alignment: Mix 0 must be the input delayed by exactly the reported latency
var (d, lat) = render(noisy, params: ["Mix": 0])  // AU parameters are 0...1
// AVAudioEngine's mixer turns a mono 44.1 kHz render down by 3 dB (not the plug-in): measure its gain with Mix 0
var xy = 0.0, xx = 0.0
for i in lat..<n { xy += Double(d[i] * noisy[i - lat]); xx += Double(noisy[i - lat] * noisy[i - lat]) }
let hostGain = Float(xy / xx)
if abs(hostGain - 1) > 0.001 { print(String(format: "(test engine gain %.4f at this rate; corrected below)", hostGain)) }
for i in 0..<n { d[i] /= hostGain }
var err: Float = 0
for i in lat..<n { err = max(err, abs(d[i] - noisy[i - lat])) }
print("reported latency \(lat) samples (\(Double(lat) / R * 1000) ms); Mix 0 vs input shifted by it: max difference \(err)")

// 2) noise removed
print(String(format: "noisy input: match to clean speech %.3f", corr(clean, noisy, s0, s1)))
for (name, red) in [("6dB", Float(6)), ("18dB", Float(18)), ("Full", Float(60))] {
    var (o, l) = render(noisy, params: ["Max reduction": (red - 3) / 57, "Mix": 1])
    for i in 0..<o.count { o[i] /= hostGain }
    let shifted = Array(o[l...]) + [Float](repeating: 0, count: l)
    save(shifted, "out/cleaned-\(name)\(tag).wav")
    // best alignment of the cleaned output with the clean speech (should be 0 if the latency is right)
    var best = 0, bv = -2.0
    for k in -(Ri / 100)...(Ri / 100) {
        var a = 0.0
        for i in stride(from: s0, to: s1, by: 4) where i + k >= 0 && i + k < n { a += Double(clean[i] * shifted[i + k]) }
        if a > bv { bv = a; best = k }
    }
    print(String(format: "Max reduction %@: noise-only %.1f -> %.1f dBFS (%.1f dB less); speech part %.1f -> %.1f dBFS; match to clean speech %.3f; timing offset %d samples",
                 name, rmsDb(noisy, Ri / 10, Ri * 9 / 10), rmsDb(shifted, Ri / 10, Ri * 9 / 10), rmsDb(noisy, Ri / 10, Ri * 9 / 10) - rmsDb(shifted, Ri / 10, Ri * 9 / 10),
                 rmsDb(noisy, s0, s1), rmsDb(shifted, s0, s1), corr(clean, shifted, s0, s1), best))
}
