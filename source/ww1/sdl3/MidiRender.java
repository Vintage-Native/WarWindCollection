// Optional OpenJDK system synthesizer. Write stereo signed 16-bit little-endian
// PCM to stdout. The SDL host owns transport, looping and notifications.
import java.io.File;
import java.io.IOException;
import java.util.Comparator;
import java.util.Map;
import java.util.PriorityQueue;
import javax.sound.midi.*;
import javax.sound.sampled.*;

class MidiRender {
    private static final int RATE = 44100;
    private record Cursor(Track track, int number, int index) {
        MidiEvent event() { return track.get(index); }
        long tick() { return event().getTick(); }
    }

    private static void render(Sequence sequence, Synthesizer synth, AudioInputStream pcm) throws Exception {
        if (sequence.getDivisionType() != Sequence.PPQ) throw new IOException("Expected PPQ timing");
        var pending = new PriorityQueue<>(Comparator.comparingLong(Cursor::tick).thenComparingInt(Cursor::number));
        var tracks = sequence.getTracks();
        for (int i = 0; i < tracks.length; ++i) pending.add(new Cursor(tracks[i], i, 0));
        long tick = 0, elapsed = 0, tempo = 500000;
        try (var receiver = synth.getReceiver()) {
            while (!pending.isEmpty()) {
                Cursor c = pending.remove();
                elapsed += Math.multiplyExact(c.tick() - tick, tempo);
                tick = c.tick();
                var message = c.event().getMessage();
                if (message instanceof MetaMessage meta) {
                    if (meta.getType() == 0x51) {
                        byte[] b = meta.getData();
                        tempo = ((b[0] & 255) << 16) | ((b[1] & 255) << 8) | (b[2] & 255);
                    }
                } else {
                    receiver.send(message, elapsed / sequence.getResolution());
                }
                if (c.index() + 1 < c.track().size())
                    pending.add(new Cursor(c.track(), c.number(), c.index() + 1));
            }
            long frames = Math.multiplyExact(elapsed, RATE) / (sequence.getResolution() * 1000000L);
            byte[] block = new byte[16384];
            while (frames > 0) {
                int n = pcm.read(block, 0, (int)Math.min(frames, block.length / 4) * 4);
                if (n <= 0) throw new IOException("Synthesizer stopped before end of track");
                System.out.write(block, 0, n);
                if (System.out.checkError()) return;
                frames -= n / 4;
            }
        }
    }

    public static void main(String[] args) throws Exception {
        var sequence = MidiSystem.getSequence(new File(args[0]));
        var format = new AudioFormat(RATE, 16, 2, true, false);
        String configured = System.getenv("WW1_SOUNDBANK");
        File bank = new File(configured != null ? configured :
            "/System/Library/Components/CoreAudio.component/Contents/Resources/gs_instruments.dls");
        boolean external = configured != null || bank.isFile();
        try (var synth = MidiSystem.getSynthesizer()) {
            // The public Synthesizer API only opens a device. OpenJDK also
            // exposes an offline stream through its AudioSynthesizer extension.
            var open = Class.forName("com.sun.media.sound.AudioSynthesizer")
                .getMethod("openStream", AudioFormat.class, Map.class);
            try (var pcm = (AudioInputStream)open.invoke(synth, format, Map.of("load default soundbank", !external))) {
                if (external && !synth.loadAllInstruments(MidiSystem.getSoundbank(bank)))
                    throw new IOException("Cannot load " + bank);
                render(sequence, synth, pcm);
            }
        }
    }
}
