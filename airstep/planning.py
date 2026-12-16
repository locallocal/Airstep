"""All plans, including model suggestions, cross this boundary."""
import re
import time
from dataclasses import dataclass

KEYS = {"tab", "up", "down", "left", "right", "page_up", "page_down"}
RISK = re.compile(
    r"密码|口令|验证码|密钥|支付|购买|下单|删除|清空|发送|转账|付款|提交|发布|卸载|"
    r"\b(password|passcode|credential|token|secret|pay|purchase|buy|delete|remove|send|"
    r"submit|publish|sudo|shutdown|transfer|uninstall|rm|format)\b", re.I)
STOP = {"停止", "停", "取消", "停下", "stop", "cancel"}
SHORTCUTS = {
    "向下滚动": "scroll -3", "下滚": "scroll -3", "scroll down": "scroll -3",
    "向上滚动": "scroll 3", "上滚": "scroll 3", "scroll up": "scroll 3",
    "点击": "click", "单击": "click", "下一页": "press page_down",
    "上一页": "press page_up", "按下制表键": "press tab", "按下 tab": "press tab",
    "next page": "press page_down", "previous page": "press page_up",
    "往下滚": "scroll -3", "往上滚": "scroll 3", "向下滚一点": "scroll -1", "向上滚一点": "scroll 1",
    "往上滚动": "scroll 3", "往下滚动": "scroll -3", "向下滚": "scroll -3", "向上滚": "scroll 3",
    "往下滚一点": "scroll -1", "往上滚一点": "scroll 1", "制表键": "press tab",
    "向上翻页": "press page_up", "上翻一页": "press page_up",
    "向下翻页": "press page_down", "下翻一页": "press page_down",
    "向上": "press up", "向下": "press down",
    "向右": "press right", "向左": "press left",
}


@dataclass(frozen=True)
class Action:
    verb: str
    arg: str = ""

    def describe(self):
        return (self.verb + " " + self.arg).strip()

    def summary(self):
        if self.verb == "scroll":
            direction = "上" if int(self.arg) > 0 else "下"
            return f"向{direction}滚动 {abs(int(self.arg))} 格"
        if self.verb == "click":
            return "点击画面中的指定位置" if self.arg else "在鼠标当前位置单击"
        if self.verb == "type":
            return f"输入 {len(self.arg)} 个字符"
        names = {"tab": "制表", "page_up": "上一页", "page_down": "下一页",
                 "up": "上方向", "down": "下方向", "left": "左方向", "right": "右方向"}
        return "按下" + names[self.arg] + "键"

    @property
    def drivable(self):
        return self.verb in {"scroll", "press"} or self == Action("click")


def normalize(text):
    return text.strip().rstrip("。！？.!?").strip().lower()


def parse(line):
    if not isinstance(line, str) or not line.isprintable() or len(line) > 160:
        raise ValueError("指令包含控制字符或长度超限。")
    line = line.strip()
    if line.startswith(("输入 ", "type ")):
        arg = line.split(" ", 1)[1].strip()
        if arg and not RISK.search(arg):
            return Action("type", arg)
    else:
        command = normalize(line)
        command = SHORTCUTS.get(command.removeprefix("请").strip(), command)
        verb, _, arg = command.partition(" ")
        if verb == "scroll" and re.fullmatch(r"-?[1-5]", arg):
            return Action(verb, arg)
        if verb == "press" and arg in KEYS:
            return Action(verb, arg)
        if verb == "click" and (not arg or re.fullmatch(r"[0-9]{1,4} [0-9]{1,4}", arg)):
            return Action(verb, arg)
    raise ValueError("动作不在允许范围内。")


def gate(lines, frame):
    if not isinstance(lines, list) or len(lines) > 6:
        raise ValueError("计划最多包含六步。")
    actions = [parse(line) for line in lines]
    for action in actions:
        if action.verb == "click" and action.arg:
            x, y = map(int, action.arg.split())
            if not frame:
                raise ValueError("尚未共享画面，请先选择共享窗口再标记坐标。")
            if x >= frame["width"] or y >= frame["height"]:
                raise ValueError("坐标超出当前画面，已拒绝整个计划。")
    return actions


def plan(text, frame, history, model):
    """Return reply, validated actions and provenance. Never trust model provenance."""
    if not text or len(text) > 1000 or not text.isprintable():
        raise ValueError("请使用单行指令，最多 1000 字。")
    if RISK.search(text):
        raise ValueError("涉及敏感或不可逆操作，已拦截。请手动处理。")
    if normalize(text) in {"几点了", "现在几点", "现在几点了", "请问现在几点", "请问现在几点了", "what time is it", "time"}:
        return time.strftime("现在是 %H 点 %M 分。"), [], "local"
    parts = re.split("[;；]", text) if not text.startswith(("输入 ", "type ")) else [text]
    try:
        lines = [parse(part).describe() for part in parts]
    except ValueError:
        if len(parts) > 1 or re.match(r"^(click|press|scroll|type|输入)(\s|$)", text, re.I):
            raise ValueError("无法识别完整指令，已拒绝。") from None
    else:
        return "", gate(lines, frame), "direct"

    if model:
        reply, lines = model.chat(text, frame, history)
        if not isinstance(reply, str) or not 0 < len(reply.strip()) <= 1200:
            raise ValueError("模型回复格式错误。")
        try:
            reply.encode("utf-8")
        except UnicodeError:
            raise ValueError("模型回复编码错误。") from None
        return reply, gate(lines, frame), "model"
    if normalize(text) in {"你好", "hello", "嗨"}:
        return "你好，我是 Airstep。可以问我时间，或说出要操作的目标。", [], "local"
    if frame:
        return (f"已收到 {frame['width']} × {frame['height']} 的画面。"
                "当前未接入视觉模型，无法解读内容。"), [], "local"
    return "本地指令模式支持问时间、点击、翻页和滚动。自由对话需要连接本机模型。", [], "local"
