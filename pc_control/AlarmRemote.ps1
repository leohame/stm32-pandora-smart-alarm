Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing

$form = New-Object System.Windows.Forms.Form
$form.Text = "Pandora STM32 Smart Alarm - PC Remote"
$form.Size = New-Object System.Drawing.Size(520, 440)
$form.StartPosition = "CenterScreen"
$form.BackColor = [System.Drawing.Color]::FromArgb(18, 26, 48)
$form.ForeColor = [System.Drawing.Color]::White

$script:port = $null

function Make-Label($text, $x, $y, $w, $h, $size=10, $bold=$false) {
    $l = New-Object System.Windows.Forms.Label
    $l.Text = $text
    $l.Location = New-Object System.Drawing.Point($x, $y)
    $l.Size = New-Object System.Drawing.Size($w, $h)
    $style = if ($bold) { [System.Drawing.FontStyle]::Bold } else { [System.Drawing.FontStyle]::Regular }
    $l.Font = New-Object System.Drawing.Font("Microsoft YaHei UI", $size, $style)
    $form.Controls.Add($l)
    return $l
}

function Make-Btn($text, $x, $y, $w, $h, $bg) {
    $b = New-Object System.Windows.Forms.Button
    $b.Text = $text
    $b.Location = New-Object System.Drawing.Point($x, $y)
    $b.Size = New-Object System.Drawing.Size($w, $h)
    $b.FlatStyle = "Flat"
    $b.BackColor = $bg
    $b.ForeColor = [System.Drawing.Color]::White
    $form.Controls.Add($b)
    return $b
}

Make-Label "Serial Port:" 16 18 85 24 10 $true | Out-Null
$cmbPort = New-Object System.Windows.Forms.ComboBox
$cmbPort.Location = New-Object System.Drawing.Point(105, 16)
$cmbPort.Size = New-Object System.Drawing.Size(110, 26)
$cmbPort.DropDownStyle = "DropDownList"
$form.Controls.Add($cmbPort)

$btnRefresh = Make-Btn "Refresh" 222 15 75 27 ([System.Drawing.Color]::FromArgb(40, 58, 100))
$btnConn    = Make-Btn "Connect" 304 15 95 27 ([System.Drawing.Color]::FromArgb(15, 118, 110))
$lblClock   = Make-Label "--:--:--" 16 55 320 46 24 $true
$lblClock.ForeColor = [System.Drawing.Color]::FromArgb(56, 217, 255)
$lblStatus  = Make-Label "Waiting for board connection..." 16 105 470 24 9 $false
$lblStatus.ForeColor = [System.Drawing.Color]::FromArgb(160, 185, 225)

$btnSync    = Make-Btn "Sync PC Time" 16 140 130 32 ([System.Drawing.Color]::FromArgb(30, 64, 130))
$btnTest    = Make-Btn "Test Alarm" 156 140 120 32 ([System.Drawing.Color]::FromArgb(154, 52, 18))
$btnStop    = Make-Btn "Remote Stop" 286 140 120 32 ([System.Drawing.Color]::FromArgb(153, 27, 27))

Make-Label "Alarm (HH:MM):" 16 190 110 24 9 $true | Out-Null
$txtAlarm = New-Object System.Windows.Forms.TextBox
$txtAlarm.Text = "08:30"
$txtAlarm.Location = New-Object System.Drawing.Point(130, 188)
$txtAlarm.Size = New-Object System.Drawing.Size(65, 24)
$form.Controls.Add($txtAlarm)

$chkAlarm = New-Object System.Windows.Forms.CheckBox
$chkAlarm.Text = "Enable"
$chkAlarm.Checked = $true
$chkAlarm.Location = New-Object System.Drawing.Point(205, 190)
$chkAlarm.Size = New-Object System.Drawing.Size(75, 24)
$form.Controls.Add($chkAlarm)

$btnSetAlarm = Make-Btn "Set Alarm" 286 186 120 28 ([System.Drawing.Color]::FromArgb(15, 118, 110))

Make-Label "Vibration:" 16 232 80 24 9 $true | Out-Null
$btnV0 = Make-Btn "Off"  100 228 65 28 ([System.Drawing.Color]::FromArgb(40, 58, 100))
$btnV1 = Make-Btn "Low"  172 228 65 28 ([System.Drawing.Color]::FromArgb(40, 58, 100))
$btnV2 = Make-Btn "Mid"  244 228 65 28 ([System.Drawing.Color]::FromArgb(40, 58, 100))
$btnV3 = Make-Btn "High" 316 228 65 28 ([System.Drawing.Color]::FromArgb(40, 58, 100))

Make-Label "Buzzer:" 16 270 80 24 9 $true | Out-Null
$btnB0 = Make-Btn "Off"    100 266 65 28 ([System.Drawing.Color]::FromArgb(40, 58, 100))
$btnB1 = Make-Btn "Gentle" 172 266 65 28 ([System.Drawing.Color]::FromArgb(40, 58, 100))
$btnB2 = Make-Btn "Std"    244 266 65 28 ([System.Drawing.Color]::FromArgb(40, 58, 100))
$btnB3 = Make-Btn "Urgent" 316 266 65 28 ([System.Drawing.Color]::FromArgb(40, 58, 100))

$txtLog = New-Object System.Windows.Forms.TextBox
$txtLog.Multiline = $true
$txtLog.ReadOnly = $true
$txtLog.ScrollBars = "Vertical"
$txtLog.Location = New-Object System.Drawing.Point(16, 308)
$txtLog.Size = New-Object System.Drawing.Size(470, 82)
$txtLog.BackColor = [System.Drawing.Color]::FromArgb(10, 14, 26)
$txtLog.ForeColor = [System.Drawing.Color]::FromArgb(160, 210, 255)
$form.Controls.Add($txtLog)

function Refresh-Ports {
    $cmbPort.Items.Clear()
    $ports = [System.IO.Ports.SerialPort]::GetPortNames() | Sort-Object
    foreach ($p in $ports) { $cmbPort.Items.Add($p) | Out-Null }
    if ($cmbPort.Items.Count -gt 0) { $cmbPort.SelectedIndex = 0 }
}

function Send-Cmd($cmd) {
    if ($script:port -and $script:port.IsOpen) {
        $script:port.WriteLine($cmd)
        $txtLog.AppendText("> $cmd`r`n")
    }
}

$btnRefresh.Add_Click({ Refresh-Ports })

$btnConn.Add_Click({
    if ($script:port -and $script:port.IsOpen) {
        $script:port.Close()
        $script:port.Dispose()
        $script:port = $null
        $btnConn.Text = "Connect"
        $lblStatus.Text = "Disconnected."
        return
    }
    if (-not $cmbPort.SelectedItem) { return }
    try {
        $sp = New-Object System.IO.Ports.SerialPort($cmbPort.SelectedItem.ToString(), 115200, "None", 8, "One")
        $sp.NewLine = "`n"
        $sp.ReadTimeout = 50
        $sp.Open()
        $script:port = $sp
        $btnConn.Text = "Disconnect"
        $lblStatus.Text = "Connected to $($cmbPort.SelectedItem)"
        $now = Get-Date -Format "yyyy-MM-dd HH:mm:ss"
        Send-Cmd "TIME $now"
    } catch {
        [System.Windows.Forms.MessageBox]::Show($_.Exception.Message, "Serial Error") | Out-Null
    }
})

$btnSync.Add_Click({ Send-Cmd ("TIME " + (Get-Date -Format "yyyy-MM-dd HH:mm:ss")) })
$btnTest.Add_Click({ Send-Cmd "TEST" })
$btnStop.Add_Click({ Send-Cmd "STOP" })
$btnSetAlarm.Add_Click({
    $en = if ($chkAlarm.Checked) { 1 } else { 0 }
    Send-Cmd "ALARM $($txtAlarm.Text.Trim()) $en"
})
$btnV0.Add_Click({ Send-Cmd "VIB 0" }); $btnV1.Add_Click({ Send-Cmd "VIB 1" })
$btnV2.Add_Click({ Send-Cmd "VIB 2" }); $btnV3.Add_Click({ Send-Cmd "VIB 3" })
$btnB0.Add_Click({ Send-Cmd "BEEP 0" }); $btnB1.Add_Click({ Send-Cmd "BEEP 1" })
$btnB2.Add_Click({ Send-Cmd "BEEP 2" }); $btnB3.Add_Click({ Send-Cmd "BEEP 3" })

$timer = New-Object System.Windows.Forms.Timer
$timer.Interval = 150
$timer.Add_Tick({
    if ($script:port -and $script:port.IsOpen) {
        try {
            while ($script:port.BytesToRead -gt 0) {
                $line = $script:port.ReadLine().Trim()
                if ($line.StartsWith("{") -and $line.Contains('"time"')) {
                    $obj = $line | ConvertFrom-Json
                    $lblClock.Text = $obj.time.Split(' ')[1]
                    $lblStatus.Text = "ALM $($obj.alarm) ($(if($obj.alm_en -eq 1){'ON'}else{'OFF'})) | VIB:$($obj.vib) BP:$($obj.beep) | Roll:$($obj.roll) Pitch:$($obj.pitch)"
                } elseif ($line.Length -gt 0) {
                    $txtLog.AppendText("< $line`r`n")
                }
            }
        } catch {}
    }
})
$timer.Start()

$form.Add_FormClosing({
    $timer.Stop()
    if ($script:port -and $script:port.IsOpen) { $script:port.Close() }
})

Refresh-Ports
[void]$form.ShowDialog()
