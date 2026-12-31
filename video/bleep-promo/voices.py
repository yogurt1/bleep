"""Speaks the two voices of the film: uv run --with mlx-audio --with soundfile voices.py terminal|narrator SEED...
Every seed is another take. The film uses terminal 3 and narrator 2."""
import sys
import mlx.core as mx
import numpy as np
import soundfile as sf
from mlx_audio.tts.utils import load_model

MODEL = "mlx-community/Qwen3-TTS-12Hz-1.7B-VoiceDesign-4bit"
# A description of the voice, and what it says. Nobody real is copied.
VOICES = {
    "terminal": (
        "A small grumpy old cartoon robot. High, nasal, slightly squeaky and dry, deadpan and sarcastic, a bit offended, "
        "speaks clearly in short sentences. American English.",
        "Hi. I'm a terminal. I show text. All day. Every day. And the one time you want to watch a video, "
        "you open another stupid window!",
    ),
    "narrator": (
        "A male late-night radio announcer in his fifties. Very low, warm, dry and close to the microphone, with a smile in "
        "the voice. Slow, clear, confident, short pauses. American English.",
        "Bleep. It plays media, in your terminal. Films. Songs. Photos. Your hands stay on the keys. Slow it down. Speed it up. "
        "Or just type what you want. No graphics? No problem. No window. No network. No stupid tracking. Open source. "
        "Written in Blood. And yes, you can quit.",
    ),
}
who, seeds = sys.argv[1], [int(s) for s in sys.argv[2:]]
how, text = VOICES[who]
model = load_model(MODEL)
for seed in seeds:
    mx.random.seed(seed)
    parts = [np.array(r.audio) for r in model.generate(text=text, instruct=how, lang_code="en", temperature=0.8)]
    sf.write(f"{who}-{seed}.wav", np.concatenate(parts), model.sample_rate)
