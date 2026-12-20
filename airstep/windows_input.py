"""Per-turn UI Automation worker. Fixed source; requests travel only via stdin."""
import base64
import ctypes as c
import os
import time
from pathlib import Path

from .input_worker import InputWorker

# Tag only this process's Unicode packets. Physical keys, Esc and other
# applications' automation remain visible to the existing takeover monitor.
STAMP = int.from_bytes(os.urandom(4), "little") or 1


def event_filter(message, event):
    return not (event.flags & 0x10 and event.vkCode == 0xe7 and event.dwExtraInfo == STAMP)


def unicode_input(text):
    from ctypes import wintypes as w

    class Stroke(c.Structure):
        _fields_ = [("vk", w.WORD), ("scan", w.WORD), ("flags", w.DWORD),
                    ("time", w.DWORD), ("extra", c.c_size_t)]

    class Payload(c.Union):
        _fields_ = [("key", Stroke), ("pad", c.c_byte*(32 if c.sizeof(c.c_void_p)==8 else 24))]

    class Input(c.Structure):
        _fields_ = [("kind", w.DWORD), ("payload", Payload)]

    raw = text.encode("utf-16-le")
    batch = (Input*len(raw))()
    for i in range(0, len(raw), 2):
        unit = int.from_bytes(raw[i:i+2], "little")
        for up in (0, 1):
            batch[i+up].kind = 1
            batch[i+up].payload.key = Stroke(0, unit, 4 | (2*up), 0, STAMP)
    if c.windll.user32.SendInput(len(batch), batch, c.sizeof(Input)) != len(batch):
        raise ValueError("系统未确认完整输入，已停止且不会重试。")


# The worker retains the original AutomationElement, selection and value locally.
# Only status codes and explicitly requested JPEG frames cross the private pipe.
WORKER = r"""
$ErrorActionPreference='Stop'
Add-Type -AssemblyName UIAutomationClient,UIAutomationTypes,WindowsBase,System.Windows.Forms,System.Drawing
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public class AirWindow {
 [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
 [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
}
'@
[void][AirWindow]::SetProcessDPIAware()
function captureFrame {
    $b=$g=$t=$m=$null
    try {
        $r=[Windows.Forms.Screen]::PrimaryScreen.Bounds
        if ($r -ne $display) {throw 'display'}
        $b=New-Object Drawing.Bitmap($r.Width,$r.Height)
        $g=[Drawing.Graphics]::FromImage($b)
        $g.CopyFromScreen($r.Location,[Drawing.Point]::Empty,$r.Size)
        $scale=[Math]::Min(1,1280/[Math]::Max($r.Width,$r.Height))
        $t=New-Object Drawing.Bitmap($b,[int]($r.Width*$scale),[int]($r.Height*$scale))
        $m=New-Object IO.MemoryStream
        $t.Save($m,[Drawing.Imaging.ImageFormat]::Jpeg)
        if (!(validWindow)) {throw 'window'}
        return [Convert]::ToBase64String($m.ToArray())
    } finally {
        foreach ($item in @($m,$t,$g,$b)) {if ($item) {$item.Dispose()}}
    }
}
function same($a,$b) {
    return ($null -ne $a -and $null -ne $b -and [System.Windows.Automation.Automation]::Compare($a,$b))
}
function validWindow {
    return ([AirWindow]::GetForegroundWindow().ToInt64() -eq $handle)
}
function editor($node) {
    if (!$node -or !(validWindow)) {return $false}
    $info=$node.Current
    if ($info.IsPassword -or !$info.IsEnabled -or $info.IsOffscreen -or !$info.IsKeyboardFocusable) {return $false}
    if ($info.ControlType.ProgrammaticName -notin @('ControlType.Edit','ControlType.Document')) {return $false}
    if (($info.Name+' '+$info.AutomationId+' '+$info.ClassName) -match 'password|passcode|one.time.code|verification.code|credit.card|api.key|terminal|console|密码|验证码|支付|密钥|终端') {return $false}
    $rect=$info.BoundingRectangle
    if ($rect.IsEmpty -or !$rect.IntersectsWith([Windows.Rect]::new(0,0,$display.Width,$display.Height))) {return $false}
    for ($i=0;$node -and $i -lt 32;$i++) {
        if ($node.Current.ClassName -match 'ConsoleWindowClass|TerminalControl|CASCADIA_HOSTING_WINDOW_CLASS') {return $false}
        if (same $node $root) {return $true}
        $node=$walker.GetParent($node)
    }
    return $false
}
function readState($node) {
    if (!(editor $node) -or !$node.Current.HasKeyboardFocus) {return $null}
    $value=$null; $vp=$null; $tp=$null; $offset=0
    if ($node.TryGetCurrentPattern([System.Windows.Automation.ValuePattern]::Pattern,[ref]$vp)) {
        if ($vp.Current.IsReadOnly) {return $null}
        $value=$vp.Current.Value
    }
    if ($node.TryGetCurrentPattern([System.Windows.Automation.TextPattern]::Pattern,[ref]$tp)) {
        $all=$tp.DocumentRange
        $readOnly=$all.GetAttributeValue([System.Windows.Automation.TextPattern]::IsReadOnlyAttribute)
        if (!$vp -and $readOnly -isnot [bool]) {return $null}
        if ($readOnly -is [bool] -and $readOnly) {return $null}
        $ranges=$tp.GetSelection()
        if ($ranges.Count -ne 1 -or $ranges[0].GetText(1).Length) {return $null}
        $full=$all.GetText(262145)
        if (!$vp) {$value=$full}
        elseif (![string]::Equals($full,$value,[StringComparison]::Ordinal)) {return $null}
        $prefix=$all.Clone()
        $prefix.MoveEndpointByRange([System.Windows.Automation.Text.TextPatternRangeEndpoint]::End,
            $ranges[0],[System.Windows.Automation.Text.TextPatternRangeEndpoint]::Start)
        $offset=$prefix.GetText(262145).Length
    } elseif (!$vp) {return $null}
    elseif ($value.Length) {
        # ValuePattern alone can prove a completed write, never a caret position.
        $offset=-1
    }
    if ($null -eq $value -or $value.Length -gt 262144 -or $offset -gt $value.Length) {return $null}
    return @{ node=$node; value=$value; offset=$offset; pattern=$vp }
}
function focused {return [System.Windows.Automation.AutomationElement]::FocusedElement}
$walker=[System.Windows.Automation.TreeWalker]::RawViewWalker
$display=[System.Windows.Forms.Screen]::PrimaryScreen.Bounds
[Console]::WriteLine('ready')
while ($null -ne ($line=[Console]::ReadLine())) {
    try {
        $parts=$line.Split(' ')
        $op=$parts[0]; $handle=[long]$parts[1]
        if (!(validWindow)) {throw 'window'}
        if ($op -eq 'capture') {
            [Console]::WriteLine((captureFrame))
        } elseif ($op -eq 'observe') {
            $root=[System.Windows.Automation.AutomationElement]::FromHandle([IntPtr]::new($handle))
            $before=$null
            $node=focused
            if ($node -and $node.Current.IsPassword) { [Console]::WriteLine('protected'); continue }
            $before=readState $node
            if ($receipt -and (!$before -or !(same $before.node $receipt.node) -or $receipt.offset -ne $before.offset -or
                ![string]::Equals($before.value,$receipt.value,[StringComparison]::Ordinal))) {throw 'changed'}
            $wanted=$null; $receipt=$null
            if ($before) {[Console]::WriteLine('text')} else {[Console]::WriteLine('unknown')}
        } elseif ($op -eq 'focus') {
            $x=([int]$parts[2]+0.5)*$display.Width/1000
            $y=([int]$parts[3]+0.5)*$display.Height/1000
            $wanted=[System.Windows.Automation.AutomationElement]::FromPoint([Windows.Point]::new($x,$y))
            for ($i=0;$wanted -and $i -lt 5;$i++) {
                if ($wanted.Current.IsPassword) {throw 'protected'}
                if (editor $wanted) {break}
                $wanted=$walker.GetParent($wanted)
            }
            if (!(editor $wanted) -or !(validWindow)) {throw 'target'}
            [Console]::WriteLine('prepared')
        } elseif ($op -eq 'commitFocus') {
            if (!(editor $wanted) -or !(validWindow)) {throw 'changed'}
            $wanted.SetFocus()
            [Console]::WriteLine('verify')
        } elseif ($op -eq 'type') {
            $text=[Text.Encoding]::UTF8.GetString([Convert]::FromBase64String($parts[2]))
            if (!$before -or $before.offset -lt 0 -or !$text.Length) {throw 'invalid'}
            $expected=$before.value.Insert($before.offset,$text)
            [Console]::WriteLine('prepared')
        } elseif ($op -eq 'commitType') {
            $current=readState (focused)
            if (!$before -or !$current -or !(same $current.node $before.node) -or
                $before.offset -ne $current.offset -or
                ![string]::Equals($before.value,$current.value,[StringComparison]::Ordinal)) {throw 'changed'}
            $wanted=$current.node
            if (!(validWindow) -or !(same (focused) $wanted)) {throw 'changed'}
            if (!$current.value.Length -and $current.pattern) {
                $current.pattern.SetValue($text)
                [Console]::WriteLine('verify')
            } else {[Console]::WriteLine('unicode')}
        } elseif ($op -eq 'check') {
            $current=readState (focused)
            if ($current -and (same $current.node $wanted) -and
                ($parts[2] -eq 'focus' -or [string]::Equals($expected,$current.value,[StringComparison]::Ordinal))) {
                $receipt=$current
                [Console]::WriteLine('verified')
            } else {[Console]::WriteLine('pending')}
        } else {throw 'operation'}
    } catch { [Console]::WriteLine('failed') }
}
"""


class WindowsInput(InputWorker):
    def __init__(self):
        path = Path(os.environ["SystemRoot"])/"System32/WindowsPowerShell/v1.0/powershell.exe"
        super().__init__([str(path), "-NoProfile", "-STA", "-NonInteractive", "-EncodedCommand",
                          base64.b64encode(WORKER.encode("utf-16-le")).decode("ascii")])
        self.target = None
        self.started = False

    def observe(self, target, guard):
        if not self.started:
            if self._request(None, guard) != "ready":
                raise ValueError("Windows 输入服务启动失败。")
            self.started = True
        self.target = target
        return self._request(f"observe {target}",guard)

    def capture(self, guard):
        return self._request(f"capture {self.target}", guard)

    def perform(self, verb, value, guard):
        arg = value.replace(",", " ") if verb=="focus" else base64.b64encode(value.encode()).decode("ascii")
        if self._request(f"{verb} {self.target} {arg}", guard) != "prepared":
            raise ValueError("无法准备输入。")
        mode = self._request(f"commit{verb.title()} {self.target}", guard)
        if mode=="unicode" and verb=="type":
            guard()
            unicode_input(value)
        elif mode!="verify":
            raise ValueError("无法执行输入。")
        end = time.monotonic()+.65
        while time.monotonic()<end:
            if self._request(f"check {self.target} {verb}",guard)=="verified":
                return
            time.sleep(.012)
        raise ValueError("未核实聚焦或写入结果，未重复输入。")
