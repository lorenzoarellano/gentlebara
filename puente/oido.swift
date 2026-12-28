// Oído de Gentlebara: recibe voz por stdin (16 kHz, 16 bits, mono) y escribe lo que va entendiendo.
// Todo ocurre en esta Mac, con el modelo de voz de macOS 26. Salida: "p texto" parcial, "f texto" final.
@preconcurrency import AVFoundation
import Foundation
import Speech

func di(_ s: String) { FileHandle.standardOutput.write((s + "\n").data(using: .utf8)!) }

@main struct Oido {
    static func main() async {
        do { try await corre() } catch { di("e \(error.localizedDescription)"); exit(1) }
    }
    static func corre() async throws {
        let pedido = Locale(identifier: CommandLine.arguments.count > 1 ? CommandLine.arguments[1] : "es-MX")
        guard let idioma = await SpeechTranscriber.supportedLocale(equivalentTo: pedido) else { di("e idioma no disponible"); exit(1) }
        let t = SpeechTranscriber(locale: idioma, transcriptionOptions: [], reportingOptions: [.volatileResults, .fastResults], attributeOptions: [])
        if let baja = try await AssetInventory.assetInstallationRequest(supporting: [t]) { try await baja.downloadAndInstall() }
        let analiza = SpeechAnalyzer(modules: [t])
        guard let destino = await SpeechAnalyzer.bestAvailableAudioFormat(compatibleWith: [t]) else { di("e sin formato de audio"); exit(1) }
        let origen = AVAudioFormat(commonFormat: .pcmFormatInt16, sampleRate: 16000, channels: 1, interleaved: true)!
        let conv = destino == origen ? nil : AVAudioConverter(from: origen, to: destino)
        let (entrada, llave) = AsyncStream<AnalyzerInput>.makeStream()
        let lee = Task {
            var firme = ""
            for try await r in t.results {
                let s = String(r.text.characters)
                if r.isFinal { firme += s; di("p " + firme) } else { di("p " + firme + s) }
            }
            return firme
        }
        try await analiza.start(inputSequence: entrada)
        di("listo")
        await Task.detached {
            let h = FileHandle.standardInput
            var resto = Data()
            while case let d = h.availableData, !d.isEmpty {
                resto.append(d)
                let n = resto.count / 2
                guard n > 0, let b = AVAudioPCMBuffer(pcmFormat: origen, frameCapacity: AVAudioFrameCount(n)) else { continue }
                b.frameLength = AVAudioFrameCount(n)
                resto.withUnsafeBytes { _ = memcpy(b.int16ChannelData![0], $0.baseAddress!, n * 2) }
                resto = resto.count % 2 == 1 ? Data([resto.last!]) : Data()
                guard let conv else { llave.yield(AnalyzerInput(buffer: b)); continue }
                let cap = AVAudioFrameCount(Double(n) * destino.sampleRate / 16000) + 32
                guard let s = AVAudioPCMBuffer(pcmFormat: destino, frameCapacity: cap) else { continue }
                var dado = false
                conv.convert(to: s, error: nil) { _, e in
                    if dado { e.pointee = .noDataNow; return nil }
                    dado = true; e.pointee = .haveData; return b
                }
                if s.frameLength > 0 { llave.yield(AnalyzerInput(buffer: s)) }
            }
            llave.finish()
        }.value
        try await analiza.finalizeAndFinishThroughEndOfInput()
        di("f " + (try await lee.value))
    }
}
