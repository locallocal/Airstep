import argparse
import json
import os
import sys
import webbrowser

from .desktop import capabilities
from .providers import LocalModel
from .connections import CLI, CLOUD, connect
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
    parser.add_argument("--auto", action="store_true", help="确认后允许执行模型的导航计划并逐步验证")
    parser.add_argument("--desktop-pipe", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument("--tray", action="store_true", help="启用原生托盘")
    parser.add_argument("--provider", choices=["local", *CLI, *CLOUD], default="local")
    parser.add_argument("--allow-images", action="store_true", help="允许向指定模型发送共享截图及原生端全屏画面")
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
    if args.provider == "local":
        if bool(args.model_port) != bool(args.model):
            parser.error("请同时指定 --model-port 和 --model")
        model = LocalModel(args.model_port, args.model) if args.model else None
    else:
        if args.model_port:
            parser.error("只有本机 HTTP 服务可指定 --model-port")
        try:
            model = connect(args.provider, args.model or "", args.allow_images)
        except ValueError as exc:
            parser.error(str(exc))
        print("注意：开放问题交给", args.provider, "，共享画面" + ("也会发送。" if model.images else "不会发送。"),
              file=sys.stderr)
    stt = (args.stt_port, args.stt_model) if args.stt_port else None
    if args.auto and not (args.drive and model and model.images):
        parser.error("--auto 需要 --drive 和允许接收画面的视觉模型")
    with Server(args.port, model, stt, args.drive, args.auto, args.tray or args.desktop_pipe, native=args.desktop_pipe) as app:
        if args.desktop_pipe:
            from .desktop_pipe import serve
            serve(app)
            return
        url = f"http://{app.host}/#{app.secret}"
        print("请勿分享此临时链接。按 Ctrl+C 退出。", url, flush=True)
        if args.open:
            webbrowser.open(url)
        try:
            if args.tray:
                from .tray import serve
                serve(app, url)
            else:
                app.serve_forever()
        except KeyboardInterrupt:
            app.session.stop(clear=True)


if __name__ == "__main__":
    main()
