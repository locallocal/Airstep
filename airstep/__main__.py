import argparse
import json
import webbrowser

from .desktop import capabilities
from .providers import LocalModel
from .server import Server
from .session import Session


def port(value):
    number = int(value)
    if not 1 <= number <= 65535:
        raise argparse.ArgumentTypeError("端口需在 1 到 65535 之间")
    return number


def main():
    parser = argparse.ArgumentParser(description="Airstep 本机桌面助手")
    parser.add_argument("command", nargs="?", choices=["serve", "demo", "doctor"], default="serve")
    parser.add_argument("--port", type=port, default=0)
    parser.add_argument("--open", action="store_true", help="打开浏览器")
    parser.add_argument("--drive", action="store_true", help="允许逐次确认真实输入")
    parser.add_argument("--model-port", type=port)
    parser.add_argument("--model")
    parser.add_argument("--stt-port", type=port)
    parser.add_argument("--stt-model", default="whisper-1")
    args = parser.parse_args()
    info = capabilities()
    if args.command == "doctor":
        print(json.dumps(info, indent=2))
        print("只检查平台与包是否存在，未探测权限或设备。")
        return
    if args.command == "demo":
        session = Session()
        for text in ["你好", "向下滚动；press tab", "删除文件", "停止"]:
            try:
                print(text, session.ask(text))
            except ValueError as error:
                print(text, error)
        return
    if args.drive and not (info["backend"] and info["pynput"]):
        parser.error("缺少 pynput 或无支持的桌面会话，请使用默认预演。")
    if bool(args.model_port) != bool(args.model):
        parser.error("请同时指定 --model-port 和 --model")
    model = LocalModel(args.model_port, args.model) if args.model else None
    stt = (args.stt_port, args.stt_model) if args.stt_port else None
    with Server(args.port, model, stt, args.drive) as app:
        url = f"http://{app.host}/#{app.secret}"
        print("请勿分享此临时链接。按 Ctrl+C 退出。", url, flush=True)
        if args.open:
            webbrowser.open(url)
        try:
            app.serve_forever()
        except KeyboardInterrupt:
            app.session.stop(clear=True)


if __name__ == "__main__":
    main()
