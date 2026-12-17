"""Browser fixture. No desktop driver, speech service or actual model."""
from contextlib import contextmanager

from airstep.desktop_pipe import serve
from airstep.server import Server


class FixtureModel:
    name = "offline-test"

    def chat(self, text, frame, history):
        if text == "屏幕上有什么":
            return f"{frame['width']} × {frame['height']}", []
        return "查看下一屏", ["scroll -2", "press page_down"]

    def verify(self, task, action, before, after, final):
        assert before["digest"] != after["digest"]
        return "第二屏" if final else "向下滚动"


@contextmanager
def mock_arm(cancel, pin):
    assert pin
    yield lambda action: None


if __name__ == "__main__":
    with Server(model=FixtureModel(), auto=True, tray=True) as app:
        app.session.executor = lambda *_: None
        app.session.arm = mock_arm
        app.info["drive"] = True
        print(f"http://{app.host}/#{app.secret}", flush=True)
        # stdin stands in for Rust so the browser test can interrupt over the real pipe.
        serve(app, web=True)
