$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
$icon = New-Object System.Windows.Forms.NotifyIcon
$icon.Icon = [System.Drawing.SystemIcons]::Application
$icon.Text = 'Airstep'
$menu = New-Object System.Windows.Forms.ContextMenuStrip
function Send-Action([string]$action) {
    [Console]::Out.WriteLine($action)
    [Console]::Out.Flush()
}
$menu.Items.Add('Open Airstep').add_Click({ Send-Action 'open' })
$menu.Items.Add('Stop task').add_Click({ Send-Action 'stop' })
$menu.Items.Add('Quit Airstep').add_Click({
    Send-Action 'quit'
    [System.Windows.Forms.Application]::Exit()
})
$icon.ContextMenuStrip = $menu
$icon.add_DoubleClick({ Send-Action 'open' })
try {
    $icon.Visible = $true
    Send-Action 'ready'
    [System.Windows.Forms.Application]::Run()
} finally {
    $icon.Visible = $false
    $icon.Dispose()
    $menu.Dispose()
}
