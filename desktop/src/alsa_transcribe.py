"""Read a single bounded mono PCM utterance on stdin. Only talk to loopback."""
import io
import secrets
import sys
import wave

from airstep.providers import post


def transcribe(raw, port, name):
    if not 0 < len(raw) <= 192000 or len(raw) % 2 or not 0 < port <= 65535:
        raise ValueError("Invalid audio")
    if not name.isprintable() or not name.strip() or len(name) > 128:
        raise ValueError("Invalid model")
    output = io.BytesIO()
    with wave.open(output, "wb") as audio:
        audio.setparams((1, 2, 16000, 0, "NONE", ""))
        audio.writeframes(raw)
    boundary = secrets.token_hex(18)
    header = (f'--{boundary}\r\nContent-Disposition: form-data; name="model"\r\n\r\n{name}\r\n'
              f'--{boundary}\r\nContent-Disposition: form-data; name="file"; '
              f'filename="speech.wav"\r\nContent-Type: audio/wav\r\n\r\n')
    body = header.encode() + output.getvalue() + f"\r\n--{boundary}--\r\n".encode()
    result = post(port, "/v1/audio/transcriptions", body, "multipart/form-data; boundary=" + boundary)
    text = result.get("text")
    if not isinstance(text, str) or not text.isprintable() or not 0 < len(text.strip()) <= 1000:
        raise ValueError("Invalid transcript")
    return text.strip()


if __name__ == "__main__":
    print(transcribe(sys.stdin.buffer.read(192001), int(sys.argv[1]), sys.argv[2]), end="")
