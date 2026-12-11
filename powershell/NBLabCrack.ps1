<#
.SYNOPSIS
    NB 实验室 · 注册机

.DESCRIPTION
    生成离线激活码，并通过修改 hosts 文件阻断激活校验域名。

.PARAMETER HostsOn
    子进程模式：追加 hosts 阻断段后退出。

.PARAMETER HostsOff
    子进程模式：删除 hosts 阻断段后退出。

.PARAMETER Headless
    无界面模式：采集设备信息并输出激活码。

#>
param(
    [switch]$HostsOn,
    [switch]$HostsOff,
    [switch]$Headless
)

# 在线加载时 iex 无法向 param 块传参，改用环境变量传递模式。
# 本地文件运行仍可用 -HostsOn / -HostsOff / -Headless。
switch ($env:NBLAB_MODE) {
    'HostsOn'    { $HostsOn = $true }
    'HostsOff'   { $HostsOff = $true }
    'Headless'   { $Headless = $true }
}

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2.0

# ============================================================================
# 常量
# ============================================================================

$script:MaxDays      = 9999
$script:MarkStart    = '# NBLAB-ACTIVATION-BLOCK-START'
$script:MarkEnd      = '# NBLAB-ACTIVATION-BLOCK-END'
$script:BlockIp      = '0.0.0.1'
$script:ElevateWaitMs = 30000

# 构造在独立 runspace 中执行的采集脚本块。
# 采集在独立线程执行；wmic / getmac 合计耗时数秒，
# 在界面线程同步执行会阻塞消息循环，窗口在此期间无法拖动。
# runspace 不继承当前作用域，脚本块需自带依赖的常量与函数定义。
function New-DeviceCollectorScript {
    param([string[]]$FunctionNames)

    $builder = New-Object System.Text.StringBuilder

    # 依赖的常量。新 runspace 中没有 $script 作用域，因此使用普通变量
    $quoted = $script:PlaceholderValues | ForEach-Object { "'" + $_ + "'" }
    [void]$builder.AppendLine('$PlaceholderValues = @(' + ($quoted -join ',') + ')')
    $quoted = $script:VirtualOui | ForEach-Object { "'" + $_ + "'" }
    [void]$builder.AppendLine('$VirtualOui = @(' + ($quoted -join ',') + ')')
    [void]$builder.AppendLine('')

    # 依赖的函数。ScriptBlock.ToString() 只返回函数体，需补回 function 声明。
    # 函数体内的 $script: 引用改写为普通变量，与上面的常量定义对应。
    foreach ($name in $FunctionNames) {
        $fn = Get-Command -Name $name -ErrorAction Stop
        $body = $fn.ScriptBlock.ToString().Replace('$script:PlaceholderValues', '$PlaceholderValues')
        $body = $body.Replace('$script:VirtualOui', '$VirtualOui')
        [void]$builder.AppendLine('function ' + $name + ' {')
        [void]$builder.AppendLine($body)
        [void]$builder.AppendLine('}')
        [void]$builder.AppendLine('')
    }

    [void]$builder.AppendLine('Get-DeviceInfo')
    return [scriptblock]::Create($builder.ToString())
}
# 终止采集线程并释放定时器。
# 窗口关闭时调用；采集线程不随窗口自动结束，需显式停止。
function Stop-DeviceProcess {
    if ($script:DevicePowerShell) {
        try {
            $script:DevicePowerShell.Stop()
        } catch { }
        try {
            $script:DevicePowerShell.Dispose()
        } catch { }
        $script:DevicePowerShell = $null
        $script:DeviceHandle = $null
    }
    if ($script:DeviceTimer) {
        try {
            $script:DeviceTimer.Stop()
            $script:DeviceTimer.Dispose()
        } catch { }
        $script:DeviceTimer = $null
    }
}

# 隐藏本进程的控制台窗口。GUI 模式下窗口由 WinForms 提供，
# 控制台只用于 -HostsOn / -HostsOff / -Headless 三种。
if (-not ($HostsOn -or $HostsOff -or $Headless)) {
    try {
        Add-Type -Namespace Console -Name Hider -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("kernel32.dll")]
public static extern System.IntPtr GetConsoleWindow();
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool ShowWindow(System.IntPtr hWnd, int nCmdShow);
'@ -ErrorAction Stop
        $consoleHandle = [Console.Hider]::GetConsoleWindow()
        if ($consoleHandle -ne [System.IntPtr]::Zero) {
            [void][Console.Hider]::ShowWindow($consoleHandle, 0)
        }
    } catch { }
}

# v3.21.12 客户端的激活校验域名；-backend 与非 -backend 两条路径均需阻断
$script:BlockHosts = @(
    'activate-offline-backend.nobook.com',
    'activate-offline-backend.noteach.com.cn',
    'activate-offline.nobook.com',
    'activate-offline.noteach.com.cn'
)

# 学科表。App 字段标明学科所属客户端，用于生成结果的分组；
# 输出顺序由 $script:AppGroups 决定，与本表排列顺序无关。
$script:Subjects = @(
    @{ Name = '初中物理'; Pid = 'CZWlTE4lVgz9';    App = 'phy'  },
    @{ Name = '高中物理'; Pid = 'GZWLcJQXfD9W';    App = 'phy'  },
    @{ Name = '初中化学'; Pid = 'CZHXNDZHTa75';    App = 'chem' },
    @{ Name = '高中化学'; Pid = 'GZHXXV8IClkO';    App = 'chem' },
    @{ Name = '初中生物'; Pid = 'JuFhE84jRhEh';    App = 'bio'  },
    @{ Name = '高中生物'; Pid = 'EjEViMk33jNr';    App = 'bio'  },
    @{ Name = '小学科学'; Pid = 'iwjngieNGEAiEI2'; App = 'sci'  }
)

# 客户端分组表，决定输出顺序与分组标题
$script:AppGroups = @(
    @{ Title = '【NB物理实验】'; App = 'phy'  },
    @{ Title = '【NB化学实验】'; App = 'chem' },
    @{ Title = '【NB生物实验】'; App = 'bio'  },
    @{ Title = '【NB科学实验】'; App = 'sci'  }
)

# 硬盘厂商在未写入序列号时填入的占位值
$script:PlaceholderValues = @(
    'none', 'default string', 'to be filled by o.e.m.', 'to be filled by oem',
    'o.e.m.', '00000000', '000000000000', '0123456789', '1234567890',
    '123456789', 'bsn12345678901234567', 'unknown', 'standard profile',
    'not specified', 'not available', 'not defined', 'invalid', 'n/a', 'na',
    'system serial number', 'chassis serial number', 'no asset tag'
)

# 虚拟化平台的 MAC OUI 前缀（前 3 字节）
$script:VirtualOui = @(
    '000569', '000C29', '001C14', '005056',   # VMware
    '00155D', '0003FF',                        # Hyper-V
    '080027',                                  # VirtualBox
    '001C42',                                  # Parallels
    '00163E'                                   # Xen
)

function Get-HostsPath {
    # 环境变量可覆盖路径，用于对临时文件做逻辑测试
    $override = $env:NBLAB_HOSTS_PATH
    if ($override) { return $override }
    return (Join-Path $env:SystemRoot 'System32\drivers\etc\hosts')
}

# 布局边距，单位为 96 DPI 下的逻辑像素
$script:PadX       = 10
$script:PadY       = 12
$script:Gap        = 7
$script:LabelPad   = 2
$script:GroupPad   = 4
$script:ButtonPad  = 18
$script:TabPadding = 2

# ============================================================================
# 摘要
# ============================================================================

function Get-Md5Hex {
    param([string]$Text)
    $md5 = [System.Security.Cryptography.MD5]::Create()
    try {
        $bytes = [System.Text.Encoding]::UTF8.GetBytes($Text)
        $hash  = $md5.ComputeHash($bytes)
        return ([System.BitConverter]::ToString($hash) -replace '-', '').ToLowerInvariant()
    } finally {
        $md5.Dispose()
    }
}

function Get-Sha1Hex {
    param([string]$Text)
    $sha = [System.Security.Cryptography.SHA1]::Create()
    try {
        $bytes = [System.Text.Encoding]::UTF8.GetBytes($Text)
        $hash  = $sha.ComputeHash($bytes)
        return ([System.BitConverter]::ToString($hash) -replace '-', '').ToLowerInvariant()
    } finally {
        $sha.Dispose()
    }
}

<#
.SYNOPSIS
    取 md5(src) 十六进制前 4 个字符，逐字符取其 ASCII 码拼成十进制串，再截前 4 位。

.NOTES
    每个字符的 ASCII 码为 48-57 或 97-102，拼接后长度 8-12 位。
    例：md5 前 4 位 "b2a1" 对应 98、50、97、49，拼成 "98509749"，截前 4 位得 "9850"。
#>
function Get-Md5Ascii4 {
    param([string]$Text)
    $hex = Get-Md5Hex $Text
    $segment = $hex.Substring(0, 4)

    $joined = New-Object System.Text.StringBuilder
    foreach ($c in $segment.ToCharArray()) {
        [void]$joined.Append([int][char]$c)
    }
    return $joined.ToString().Substring(0, 4)
}

# ============================================================================
# 设备标识采集
# ============================================================================

function Test-PlaceholderValue {
    param([string]$Value)
    return ($script:PlaceholderValues -contains $Value.ToLowerInvariant())
}

<#
.SYNOPSIS
    判断 MAC 是否属于虚拟化平台。
    比较前剔除分隔符并统一大写，避免 "00-50-56" 与 "00:50:56" 因写法不同而漏判。
#>
function Test-VirtualMac {
    param([string]$Mac)
    $hex = ($Mac -replace '[:\.\-]', '').ToUpperInvariant()
    if ($hex.Length -lt 6) { return $false }
    foreach ($oui in $script:VirtualOui) {
        if ($hex.StartsWith($oui)) { return $true }
    }
    return $false
}

<#
.SYNOPSIS
    读取系统盘序列号。

.NOTES
    WMIC 优先；Windows 11 已不再内置该命令，失败时改用 CIM 查询。
    跳过含 serialnumber 的表头行，返回第一行有效内容；占位值视为未读取到。
#>
function Read-DiskSerial {
    $output = $null

    try {
        $output = & cmd /c 'wmic diskdrive where "index=0" get serialnumber' 2>$null
        if ($LASTEXITCODE -ne 0) { $output = $null }
    } catch {
        $output = $null
    }

    if (-not $output) {
        try {
            $output = (Get-CimInstance Win32_DiskDrive -ErrorAction Stop |
                       Where-Object { $_.Index -eq 0 }).SerialNumber
        } catch {
            return ''
        }
    }

    if (-not $output) { return '' }

    foreach ($line in (@($output) -split "`r?`n")) {
        $value = $line.Trim()
        if ($value -and $value -notmatch 'serialnumber') {
            if (Test-PlaceholderValue $value) { return '' }
            return $value
        }
    }
    return ''
}

<#
.SYNOPSIS
    从 getmac 输出中提取物理网卡 MAC。

.NOTES
    保持 getmac 的原始写法（连字符、大写），过滤虚拟网卡前缀与占位值并去重。
#>
function Get-PhysicalMacs {
    $output = $null
    try {
        $output = & cmd /c 'getmac' 2>$null
        if ($LASTEXITCODE -ne 0) { return @() }
    } catch {
        return @()
    }
    if (-not $output) { return @() }

    $text = (@($output) -join "`n")
    # 六组十六进制以连字符或冒号分隔
    $pattern = [regex]'(?:[0-9A-Fa-f]{2}[:-]){5}[0-9A-Fa-f]{2}'

    $result = New-Object System.Collections.ArrayList
    foreach ($m in $pattern.Matches($text)) {
        $mac = $m.Value
        if (Test-VirtualMac $mac) { continue }
        if (Test-PlaceholderValue $mac) { continue }
        if (-not $result.Contains($mac)) { [void]$result.Add($mac) }
    }
    return $result.ToArray()
}

<#
.SYNOPSIS
    采集设备标识，返回 Uuids 与 Fingerprint 两个字段。

.NOTES
    顺序固定为：系统盘序列号在前，各网卡 MAC 在后（按 getmac 输出顺序）。
    uuid[i] = sha1(["browser","javascript","<原始值>"])，JSON 序列化不带空格。
    Fingerprint = md5(uuid[0] + uuid[1] + ...)，分隔符为空串。
#>
function Get-DeviceInfo {
    $rawValues = New-Object System.Collections.ArrayList

    $serial = Read-DiskSerial
    if ($serial) { [void]$rawValues.Add($serial) }

    foreach ($mac in (Get-PhysicalMacs)) { [void]$rawValues.Add($mac) }

    $uuids = New-Object System.Collections.ArrayList
    $quote = [char]34
    foreach ($raw in $rawValues) {
        $json = '[' + $quote + 'browser' + $quote + ',' +
                $quote + 'javascript' + $quote + ',' + $quote + $raw + $quote + ']'
        [void]$uuids.Add((Get-Sha1Hex $json))
    }

    $fingerprint = ''
    if ($uuids.Count -gt 0) {
        $fingerprint = Get-Md5Hex ($uuids -join '')
    }

    return [pscustomobject]@{
        Uuids       = $uuids.ToArray()
        Fingerprint = $fingerprint
    }
}

# ============================================================================
# 激活码生成
# ============================================================================

<#
.SYNOPSIS
    生成全部学科的激活码。

.NOTES
    激活码结构为 D + DD + S + C，各 4 位：
      D  = md5ascii4(Fingerprint)
      DD = 有效天数，四位补零
      S  = md5ascii4(学科 Pid)
      C  = md5ascii4(Fingerprint + DD + 学科 Pid)
#>
function New-ActivationCodes {
    param(
        [Parameter(Mandatory)][string]$Fingerprint,
        [Parameter(Mandatory)][int]$Days
    )

    if ($Days -lt 1) { $Days = 1 }
    if ($Days -gt $script:MaxDays) { $Days = $script:MaxDays }

    $dd = $Days.ToString().PadLeft(4, '0')
    $d  = Get-Md5Ascii4 $Fingerprint

    $codes = @()
    foreach ($subject in $script:Subjects) {
        $pidValue = [string]($subject['Pid'])
        $s = Get-Md5Ascii4 $pidValue
        $c = Get-Md5Ascii4 ($Fingerprint + $dd + $pidValue)

        $plain = $d + $dd + $s + $c
        $formatted = $plain.Substring(0, 4) + '-' +
                     $plain.Substring(4, 4) + '-' +
                     $plain.Substring(8, 4) + '-' +
                     $plain.Substring(12, 4)

        $codes += @{
            Name = [string]($subject['Name'])
            App  = [string]($subject['App'])
            Pid  = $pidValue
            Code = $formatted
        }
    }
    return $codes
}

<#
.SYNOPSIS
    按 $script:AppGroups 的分组顺序输出激活码文本。

.NOTES
    组内第一条前输出分组标题；相邻两组之间留一个空行。
    行分隔符为 CR LF；只含 LF 的文本会被 WinForms TextBox 显示为单行。
#>
function Format-CodeOutput {
    param([object[]]$Codes)

    $newline = "`r`n"
    $builder = New-Object System.Text.StringBuilder

    foreach ($group in $script:AppGroups) {
        $lines = @()
        foreach ($code in $Codes) {
            if ($code['App'] -ne $group['App']) { continue }
            $lines += ('    ' + $code['Name'] + '  ' + $code['Code'])
        }
        if ($lines.Count -gt 0) {
            if ($builder.Length -gt 0) { [void]$builder.Append($newline) }
            [void]$builder.Append($group['Title'] + $newline)
            foreach ($line in $lines) { [void]$builder.Append($line + $newline) }
        }
    }
    return $builder.ToString().TrimEnd()
}

# ============================================================================
# hosts 阻断
# ============================================================================

<#
.SYNOPSIS
    判定阻断状态：START 与 END 成对出现，且 END 位于 START 之后。
#>
function Test-HostsBlockActive {
    $hostsPath = Get-HostsPath
    if (-not (Test-Path -LiteralPath $hostsPath)) { return $false }

    $state = 0
    $blocked = $false
    foreach ($line in [IO.File]::ReadAllLines($hostsPath, [Text.Encoding]::Default)) {
        $trimmed = $line.Trim()
        if ($trimmed -eq $script:MarkStart) {
            $state = 1
        } elseif ($trimmed -eq $script:MarkEnd) {
            if ($state -eq 1) {
                $blocked = $true
                break
            }
        }
    }
    return $blocked
}

<#
.SYNOPSIS
    追加 hosts 阻断段。

.NOTES
    仅当文件非空且末尾不是换行符时补一个换行，避免标记行与上一行粘连。
    不写前置空行，反复开关不会累积空白行。
#>
function Add-HostsBlock {
    $hostsPath = Get-HostsPath

    if (Test-HostsBlockActive) { return $true }

    $needNewline = $false
    if ([IO.File]::Exists($hostsPath)) {
        $bytes = [IO.File]::ReadAllBytes($hostsPath)
        if ($bytes.Length -gt 0 -and $bytes[$bytes.Length - 1] -ne 10) {
            $needNewline = $true
        }
    }

    $builder = New-Object System.Text.StringBuilder
    if ($needNewline) { [void]$builder.Append("`r`n") }
    [void]$builder.Append($script:MarkStart + "`r`n")
    foreach ($domain in $script:BlockHosts) {
        [void]$builder.Append($script:BlockIp + ' ' + $domain + "`r`n")
    }
    [void]$builder.Append($script:MarkEnd + "`r`n")

    try {
        $stream = [IO.File]::Open($hostsPath, [IO.FileMode]::Append, [IO.FileAccess]::Write)
        try {
            $data = [Text.Encoding]::Default.GetBytes($builder.ToString())
            $stream.Write($data, 0, $data.Length)
            $stream.Flush()
        } finally {
            $stream.Close()
        }
        return $true
    } catch {
        return $false
    }
}

<#
.SYNOPSIS
    删除 hosts 阻断段。

.NOTES
    删除规则：
      START 与 END 成对  → 整段删除，含两端标记行
      仅有 START        → 只删该行，其余内容原样保留
      仅有 END          → 只删该行
      均无标记          → 不写文件
    删除后内容为空时写回一个换行，避免 hosts 变成 0 字节。
#>
function Remove-HostsBlock {
    $hostsPath = Get-HostsPath
    if (-not [IO.File]::Exists($hostsPath)) { return $true }

    $raw = [IO.File]::ReadAllText($hostsPath, [Text.Encoding]::Default)
    if ([string]::IsNullOrEmpty($raw)) { return $true }

    # 按行拆分，保留每行的结束符以便原样写回
    $lines = [regex]::Matches($raw, '[^\r\n]*(?:\r\n|\n|\r|$)') |
             ForEach-Object { $_.Value } |
             Where-Object { $_ -ne '' }

    $output = New-Object System.Text.StringBuilder
    $index = 0
    $changed = $false
    while ($index -lt $lines.Count) {
        $content = $lines[$index].TrimEnd("`r", "`n")

        if ($content.Trim() -eq $script:MarkStart) {
            # 向后查找配对的 END
            $pairedAt = -1
            for ($k = $index + 1; $k -lt $lines.Count; $k++) {
                if ($lines[$k].TrimEnd("`r", "`n").Trim() -eq $script:MarkEnd) {
                    $pairedAt = $k
                    break
                }
            }
            if ($pairedAt -ge 0) {
                $index = $pairedAt + 1
            } else {
                $index++
            }
            $changed = $true
            continue
        }

        if ($content.Trim() -eq $script:MarkEnd) {
            $index++
            $changed = $true
            continue
        }

        [void]$output.Append($lines[$index])
        $index++
    }

    if (-not $changed) { return $true }

    $text = $output.ToString()
    if ([string]::IsNullOrEmpty($text)) { $text = "`r`n" }

    try {
        [IO.File]::WriteAllText($hostsPath, $text, [Text.Encoding]::Default)
        return $true
    } catch {
        return $false
    }
}

function Test-IsElevated {
    try {
        $identity = [System.Security.Principal.WindowsIdentity]::GetCurrent()
        $principal = New-Object System.Security.Principal.WindowsPrincipal($identity)
        return $principal.IsInRole([System.Security.Principal.WindowsBuiltInRole]::Administrator)
    } catch {
        return $false
    }
}

<#
.SYNOPSIS
    以管理员权限启动自身子进程，执行一次 hosts 修改。

.NOTES
    成功返回 $true；用户取消 UAC 或写入失败返回 $false。
    取消与失败的原因通过 $script:LastElevateError 区分：cancel / timeout / noelevate / write / launch。
#>
function Invoke-ElevatedHostsCommand {
    param([bool]$Enabled)

    # 在线加载时 $PSCommandPath 为空，无法通过 -File 重新调用自身，
    # 此时不再尝试提权，由调用方提示用户以管理员身份运行。
    if (-not $PSCommandPath) {
        $script:LastElevateError = 'noelevate'
        return $false
    }

    $script:LastElevateError = ''
    $argument = if ($Enabled) { '-HostsOn' } else { '-HostsOff' }

    try {
        $process = Start-Process -FilePath 'powershell.exe' `
            -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-WindowStyle', 'Hidden',
                            '-File', $PSCommandPath, $argument) `
            -Verb RunAs -WindowStyle Hidden -PassThru -ErrorAction Stop

        if (-not $process.WaitForExit($script:ElevateWaitMs)) {
            # 超时后终止子进程，避免残留
            try { $process.Kill() } catch { }
            $script:LastElevateError = 'timeout'
            return $false
        }
        if ($process.ExitCode -eq 0) { return $true }
        $script:LastElevateError = 'write'
        return $false
    } catch {
        # Start-Process -Verb RunAs 在用户取消 UAC 时抛出含 "cancel" 的异常
        if ($_.Exception.Message -match 'cancel') {
            $script:LastElevateError = 'cancel'
        } else {
            $script:LastElevateError = 'launch'
        }
        return $false
    }
}

<#
.SYNOPSIS
    切换 hosts 阻断状态。已提权时直接写入，未提权时启动提权子进程。
#>
function Set-HostsBlock {
    param([bool]$Enabled)

    if (Test-IsElevated) {
        if ($Enabled) { return (Add-HostsBlock) }
        return (Remove-HostsBlock)
    }
    return (Invoke-ElevatedHostsCommand -Enabled $Enabled)
}

# ============================================================================
# 无界面模式
# ============================================================================

function Invoke-Headless {
    $device = Get-DeviceInfo

    Write-Host '=== 设备 ==='
    for ($i = 0; $i -lt $device.Uuids.Count; $i++) {
        Write-Host ('  [' + $i + '] ' + $device.Uuids[$i])
    }
    Write-Host ('  指纹 = ' + $device.Fingerprint)
    Write-Host ''

    Write-Host (Format-CodeOutput -Codes (New-ActivationCodes -Fingerprint $device.Fingerprint -Days $script:MaxDays))
    Write-Host ''
    Write-Host ('阻断状态: ' + $(if (Test-HostsBlockActive) { '已阻断' } else { '未阻断' }))
}

# ============================================================================
# 界面
# ============================================================================

<#
.SYNOPSIS
    显示注册机主窗口。

.NOTES
    DPI 感知优先使用 Per-Monitor V2；系统消息字体已按当前 DPI 提供，不做字号缩放。
    布局数值以 96 DPI 逻辑像素书写，经 Scale-Value 换算为物理像素。
#>
function Show-Gui {
    Add-Type -AssemblyName System.Windows.Forms
    Add-Type -AssemblyName System.Drawing

    [System.Windows.Forms.Application]::EnableVisualStyles()

    try {
        Add-Type -Namespace Dpi -Name Aware -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool SetProcessDpiAwarenessContext(System.IntPtr value);
'@ -ErrorAction Stop
        [void][Dpi.Aware]::SetProcessDpiAwarenessContext([IntPtr](-4))
    } catch {
        try { [void][System.Windows.Forms.Application]::SetHighDpiMode(2) } catch { }
    }

    $script:Dpi = 96
    try {
        $graphics = [System.Drawing.Graphics]::FromHwnd([IntPtr]::Zero)
        if ($graphics) {
            $script:Dpi = [int]$graphics.DpiX
            $graphics.Dispose()
        }
    } catch { }
    if ($script:Dpi -le 0) { $script:Dpi = 96 }
    $script:Scale = $script:Dpi / 96.0

    # 把 96 DPI 下的逻辑像素换算成当前 DPI 的物理像素
    function Scale-Value([double]$Value) {
        return [int][Math]::Round($Value * $script:Scale)
    }

    $uiFont = [System.Drawing.SystemFonts]::MessageBoxFont
    $monoFont = New-Object System.Drawing.Font('Consolas', $uiFont.Size,
                    [System.Drawing.FontStyle]::Regular, [System.Drawing.GraphicsUnit]::Point)

    $script:Uuids      = @()
    $script:Fingerprint = ''
    $script:Codes      = @()
    $script:DaysBusy   = $false
    $script:DevicePowerShell = $null
    $script:DeviceTimer = $null

    # ---------- 窗口 ----------

    $form = New-Object System.Windows.Forms.Form
    $form.Text = 'NB 实验室 · 注册机'
    $form.Font = $uiFont
    $form.AutoScaleMode = [System.Windows.Forms.AutoScaleMode]::None
    $form.StartPosition = 'CenterScreen'
    $form.FormBorderStyle = 'Sizable'
    $form.MaximizeBox = $false
    $form.BackColor = [System.Drawing.SystemColors]::Control

    # 按 96 DPI 下的 620 × 620 设定初始尺寸，并按屏幕工作区收缩
    $initialWidth = Scale-Value 620
    $initialHeight = Scale-Value 620
    $workArea = [System.Windows.Forms.Screen]::PrimaryScreen.WorkingArea
    if ($initialWidth -gt $workArea.Width - (Scale-Value 40)) {
        $initialWidth = $workArea.Width - (Scale-Value 40)
    }
    if ($initialHeight -gt $workArea.Height - (Scale-Value 40)) {
        $initialHeight = $workArea.Height - (Scale-Value 40)
    }
    $form.ClientSize = New-Object System.Drawing.Size($initialWidth, $initialHeight)
    $form.MinimumSize = New-Object System.Drawing.Size((Scale-Value 520), (Scale-Value 520))

    # ---------- Tab 页 ----------

    $tabs = New-Object System.Windows.Forms.TabControl
    $tabs.Dock = 'Fill'
    $tabs.DrawMode = [System.Windows.Forms.TabDrawMode]::OwnerDrawFixed
    # 标签头在默认尺寸上各方向增加少量内边距
    $tabs.Padding = New-Object System.Drawing.Point((Scale-Value ($script:TabPadding + 4)), (Scale-Value ($script:TabPadding + 1)))
    $form.Controls.Add($tabs)

    # 页面 Padding 与 win32 版的内容区边距一致：左右 padX，上下 padY
    $pagePadding = New-Object System.Windows.Forms.Padding(
        (Scale-Value $script:PadX), (Scale-Value $script:PadY),
        (Scale-Value $script:PadX), (Scale-Value $script:PadY))

    $pageActivation = New-Object System.Windows.Forms.TabPage
    $pageActivation.Text = '激活码'
    $pageActivation.BackColor = [System.Drawing.SystemColors]::Control
    $pageActivation.Padding = $pagePadding
    [void]$tabs.TabPages.Add($pageActivation)

    $pageHosts = New-Object System.Windows.Forms.TabPage
    $pageHosts.Text = '联网阻断'
    $pageHosts.BackColor = [System.Drawing.SystemColors]::Control
    $pageHosts.Padding = $pagePadding
    [void]$tabs.TabPages.Add($pageHosts)

    # ---------- 激活码页控件 ----------

    $labelUuid = New-Object System.Windows.Forms.Label
    $labelUuid.Text = '设备 UUID（系统盘序列号 + 物理网卡 MAC，SHA-1 摘要）'
    $labelUuid.AutoSize = $true
    $pageActivation.Controls.Add($labelUuid)

    $textBoxUuid = New-Object System.Windows.Forms.TextBox
    $textBoxUuid.Multiline  = $true
    $textBoxUuid.ReadOnly   = $true
    $textBoxUuid.ScrollBars = 'Vertical'
    $textBoxUuid.WordWrap   = $false
    $textBoxUuid.Font       = $monoFont
    $textBoxUuid.BackColor  = [System.Drawing.SystemColors]::Window
    $pageActivation.Controls.Add($textBoxUuid)

    $labelFingerprint = New-Object System.Windows.Forms.Label
    $labelFingerprint.Text = '设备指纹（md5(uuid[0]+...+uuid[n])）'
    $labelFingerprint.AutoSize = $true
    $pageActivation.Controls.Add($labelFingerprint)

    $textBoxFingerprint = New-Object System.Windows.Forms.TextBox
    $textBoxFingerprint.ReadOnly  = $true
    $textBoxFingerprint.Font      = $monoFont
    $textBoxFingerprint.BackColor = [System.Drawing.SystemColors]::Window
    $pageActivation.Controls.Add($textBoxFingerprint)

    $buttonReload = New-Object System.Windows.Forms.Button
    $buttonReload.Text = '重新读取'
    $pageActivation.Controls.Add($buttonReload)

    $labelDays = New-Object System.Windows.Forms.Label
    $labelDays.Text = '有效天数'
    $labelDays.AutoSize = $true
    $pageActivation.Controls.Add($labelDays)

    $textBoxDays = New-Object System.Windows.Forms.TextBox
    $textBoxDays.Text = '9999'
    $textBoxDays.MaxLength = 4
    $textBoxDays.BackColor = [System.Drawing.SystemColors]::Window
    $pageActivation.Controls.Add($textBoxDays)

    $buttonGenerate = New-Object System.Windows.Forms.Button
    $buttonGenerate.Text = '生成激活码'
    $pageActivation.Controls.Add($buttonGenerate)

    $labelStatus = New-Object System.Windows.Forms.Label
    $labelStatus.Text = '就绪'
    $labelStatus.AutoSize = $true
    $pageActivation.Controls.Add($labelStatus)

    $labelResult = New-Object System.Windows.Forms.Label
    $labelResult.Text = '生成结果（激活时请断网，后续可联网）'
    $labelResult.AutoSize = $true
    $pageActivation.Controls.Add($labelResult)

    $textBoxResult = New-Object System.Windows.Forms.TextBox
    $textBoxResult.Multiline  = $true
    $textBoxResult.ReadOnly   = $true
    $textBoxResult.ScrollBars = 'Vertical'
    $textBoxResult.WordWrap   = $false
    $textBoxResult.Font       = $monoFont
    $textBoxResult.BackColor  = [System.Drawing.SystemColors]::Window
    $pageActivation.Controls.Add($textBoxResult)

    # ---------- 联网阻断页控件 ----------

    $labelHostsTitle = New-Object System.Windows.Forms.Label
    $labelHostsTitle.Text = '联网阻断'
    $labelHostsTitle.AutoSize = $true
    $pageHosts.Controls.Add($labelHostsTitle)

    $buttonHosts = New-Object System.Windows.Forms.Button
    $buttonHosts.Text = '开启阻断'
    $pageHosts.Controls.Add($buttonHosts)

    $labelHostsState = New-Object System.Windows.Forms.Label
    $labelHostsState.Text = '当前状态：未阻断'
    $labelHostsState.AutoSize = $true
    $pageHosts.Controls.Add($labelHostsState)

    $labelHostsMessage = New-Object System.Windows.Forms.Label
    $labelHostsMessage.Text = '就绪'
    $labelHostsMessage.AutoSize = $true
    $pageHosts.Controls.Add($labelHostsMessage)

    $labelDescription = New-Object System.Windows.Forms.Label
    $labelDescription.Text = "实现方式：修改系统 hosts 文件，把以下激活域名指向 0.0.0.1。`r`n" +
                             "· activate-offline-backend.nobook.com`r`n" +
                             "· activate-offline-backend.noteach.com.cn`r`n" +
                             "· activate-offline.nobook.com`r`n" +
                             "· activate-offline.noteach.com.cn`r`n" +
                             "`r`n" +
                             "仅阻断上述激活校验域名，登录、实验数据、课件、软件更新等其它联网功能不受影响。"
    $labelDescription.AutoSize = $true
    $pageHosts.Controls.Add($labelDescription)

    # ---------- 控件引用 ----------

    $script:Controls = @{
        Tabs             = $tabs
        PageActivation   = $pageActivation
        PageHosts        = $pageHosts
        UiFont           = $uiFont
        MonoFont         = $monoFont
        LabelUuid        = $labelUuid
        TextBoxUuid      = $textBoxUuid
        LabelFingerprint = $labelFingerprint
        TextBoxFingerprint = $textBoxFingerprint
        ButtonReload     = $buttonReload
        LabelDays        = $labelDays
        TextBoxDays      = $textBoxDays
        ButtonGenerate   = $buttonGenerate
        LabelStatus      = $labelStatus
        LabelResult      = $labelResult
        TextBoxResult    = $textBoxResult
        LabelHostsTitle  = $labelHostsTitle
        ButtonHosts      = $buttonHosts
        LabelHostsState  = $labelHostsState
        LabelHostsMessage = $labelHostsMessage
        LabelDescription = $labelDescription
    }

    # ---------- 布局 ----------

    # 测量文本在指定字体下的像素宽度
    function Measure-Text([string]$Text, $Font) {
        $g = $pageActivation.CreateGraphics()
        try {
            $size = $g.MeasureString($Text, $Font)
            return [int][Math]::Ceiling($size.Width)
        } finally {
            $g.Dispose()
        }
    }

    function Layout-ActivationPage([int]$X, [int]$Y, [int]$Width, [int]$Height) {
        $c = $script:Controls
        $textHeightUi = [int][Math]::Ceiling($c.UiFont.GetHeight())
        $textHeightMono = [int][Math]::Ceiling($c.MonoFont.GetHeight())

        $labelHeight = $textHeightUi + (Scale-Value 3)
        $editHeight  = $textHeightUi + (Scale-Value 9)
        $buttonHeight = $textHeightUi + (Scale-Value 13)
        $gap         = Scale-Value $script:Gap
        $cy = $Y
        $bottom = $Y + $Height

        $c.LabelUuid.Location = New-Object System.Drawing.Point($X, $cy)
        $cy += $labelHeight + (Scale-Value $script:LabelPad)

        # UUID 框固定为三行高度；行数超出时使用垂直滚动，界面高度不随数据量变化
        $uuidHeight = $textHeightMono * 3 + (Scale-Value 10)
        $c.TextBoxUuid.Location = New-Object System.Drawing.Point($X, $cy)
        $c.TextBoxUuid.Size     = New-Object System.Drawing.Size($Width, $uuidHeight)
        $cy += $uuidHeight + $gap

        $c.LabelFingerprint.Location = New-Object System.Drawing.Point($X, $cy)
        $cy += $labelHeight + (Scale-Value $script:LabelPad)
        $c.TextBoxFingerprint.Location = New-Object System.Drawing.Point($X, $cy)
        $c.TextBoxFingerprint.Size     = New-Object System.Drawing.Size($Width, $editHeight)
        $cy += $editHeight + $gap

        $reloadWidth = (Measure-Text '重新读取' $c.UiFont) + (Scale-Value 30)
        if ($reloadWidth -lt (Scale-Value 96)) { $reloadWidth = Scale-Value 96 }
        $c.ButtonReload.Location = New-Object System.Drawing.Point($X, $cy)
        $c.ButtonReload.Size     = New-Object System.Drawing.Size($reloadWidth, $buttonHeight)
        $cy += $buttonHeight + $gap

        # 一行三项：有效天数标签、天数输入框、生成按钮。
        # 三者高度不同，各自在本行内垂直居中，视觉中心线保持一致。
        $labelDaysWidth = (Measure-Text '有效天数' $c.UiFont) + (Scale-Value 2)
        $daysWidth      = (Measure-Text '9999' $c.UiFont) + (Scale-Value 34)
        $labelTop  = $cy + [int](($buttonHeight - $labelHeight) / 2)
        $editTop   = $cy + [int](($buttonHeight - $editHeight) / 2)

        $c.LabelDays.Location = New-Object System.Drawing.Point($X, $labelTop)
        $c.TextBoxDays.Location = New-Object System.Drawing.Point(($X + $labelDaysWidth + (Scale-Value $script:GroupPad)), $editTop)
        $c.TextBoxDays.Size     = New-Object System.Drawing.Size($daysWidth, $editHeight)

        $generateWidth = (Measure-Text '生成激活码' $c.UiFont) + (Scale-Value 30)
        if ($generateWidth -lt (Scale-Value 110)) { $generateWidth = Scale-Value 110 }
        $c.ButtonGenerate.Location = New-Object System.Drawing.Point(
            ($X + $labelDaysWidth + (Scale-Value $script:GroupPad) + $daysWidth + (Scale-Value $script:ButtonPad)), $cy)
        $c.ButtonGenerate.Size     = New-Object System.Drawing.Size($generateWidth, $buttonHeight)
        $cy += $buttonHeight + $gap

        $c.LabelStatus.Location = New-Object System.Drawing.Point($X, $cy)
        $cy += $labelHeight + $gap

        $c.LabelResult.Location = New-Object System.Drawing.Point($X, $cy)
        $cy += $labelHeight + (Scale-Value $script:LabelPad)

        $resultHeight = $bottom - $cy
        if ($resultHeight -lt $editHeight * 2) { $resultHeight = $editHeight * 2 }
        $c.TextBoxResult.Location = New-Object System.Drawing.Point($X, $cy)
        $c.TextBoxResult.Size     = New-Object System.Drawing.Size($Width, $resultHeight)
    }

    function Layout-HostsPage([int]$X, [int]$Y, [int]$Width, [int]$Height) {
        $c = $script:Controls
        $textHeightUi = [int][Math]::Ceiling($c.UiFont.GetHeight())

        $labelHeight = $textHeightUi + (Scale-Value 3)
        $buttonHeight = $textHeightUi + (Scale-Value 13)
        $gap = Scale-Value $script:Gap
        $cy = $Y

        $c.LabelHostsTitle.Location = New-Object System.Drawing.Point($X, $cy)
        $cy += $labelHeight + $gap

        # 阻断按钮与状态文字同行，两者垂直居中
        $buttonWidth = (Measure-Text '关闭阻断' $c.UiFont) + (Scale-Value 40)
        if ($buttonWidth -lt (Scale-Value 120)) { $buttonWidth = Scale-Value 120 }
        $c.ButtonHosts.Location = New-Object System.Drawing.Point($X, $cy)
        $c.ButtonHosts.Size     = New-Object System.Drawing.Size($buttonWidth, $buttonHeight)
        $c.LabelHostsState.Location = New-Object System.Drawing.Point(
            ($X + $buttonWidth + (Scale-Value $script:GroupPad)),
            ($cy + [int](($buttonHeight - $textHeightUi) / 2)))
        $cy += $buttonHeight + $gap

        $c.LabelHostsMessage.Location = New-Object System.Drawing.Point($X, $cy)
        $cy += $labelHeight + $gap

        # 说明文字按内容所需高度给框；剩余高度不足时收缩，避免最后一行被裁掉
        $used  = $textHeightUi * 10 + (Scale-Value 16)
        $avail = ($Y + $Height) - $cy
        $descriptionHeight = if ($used -lt $avail) { $used } else { $avail }
        if ($descriptionHeight -lt $textHeightUi * 3) { $descriptionHeight = $textHeightUi * 3 }
        $c.LabelDescription.MaximumSize = New-Object System.Drawing.Size($Width, 0)
        $c.LabelDescription.Location = New-Object System.Drawing.Point($X, $cy)
    }

    # 按各页面的客户区布局；边距由页面 Padding 提供
    function Layout-Window {
        $c = $script:Controls
        foreach ($page in @($c.PageActivation, $c.PageHosts)) {
            $width = $page.ClientSize.Width - $page.Padding.Left - $page.Padding.Right
            $height = $page.ClientSize.Height - $page.Padding.Top - $page.Padding.Bottom
            if ($width -le 0 -or $height -le 0) { continue }
            if ($width -lt (Scale-Value 120)) { $width = Scale-Value 120 }
            if ($height -lt (Scale-Value 120)) { $height = Scale-Value 120 }

            $x = $page.Padding.Left
            $y = $page.Padding.Top
            if ($page -eq $c.PageActivation) {
                Layout-ActivationPage $x $y $width $height
            } else {
                Layout-HostsPage $x $y $width $height
            }
        }
    }

    $script:LayoutWindow = ${function:Layout-Window}
    $script:RefreshHostsState = {
        $on = Test-HostsBlockActive
        $script:Controls.ButtonHosts.Text = $(if ($on) { '关闭阻断' } else { '开启阻断' })
        $script:Controls.LabelHostsState.Text = $(if ($on) { '当前状态：已阻断' } else { '当前状态：未阻断' })
    }

    # ---------- 自绘标签 ----------

    # 标签页背景与窗体同色；未选中项不绘制底边
    $tabs.add_DrawItem({
        param($sender, $e)
        $graphics = $e.Graphics
        $index = $e.Index
        $rect = $sender.GetTabRect($index)
        $face = [System.Drawing.SystemColors]::Control
        $dark = [System.Drawing.SystemColors]::ControlDark
        $text = [System.Drawing.SystemColors]::ControlText

        $brush = New-Object System.Drawing.SolidBrush($face)
        $graphics.FillRectangle($brush, $rect)
        $brush.Dispose()

        $pen = New-Object System.Drawing.Pen($dark)
        $graphics.DrawLine($pen, $rect.Left, $rect.Top, $rect.Right - 1, $rect.Top)
        $graphics.DrawLine($pen, $rect.Left, $rect.Top, $rect.Left, $rect.Bottom - 1)
        $graphics.DrawLine($pen, $rect.Right - 1, $rect.Top, $rect.Right - 1, $rect.Bottom - 1)
        if ($index -ne $sender.SelectedIndex) {
            $graphics.DrawLine($pen, $rect.Left, $rect.Bottom - 1, $rect.Right - 1, $rect.Bottom - 1)
        }
        $pen.Dispose()

        $format = New-Object System.Drawing.StringFormat
        $format.Alignment = [System.Drawing.StringAlignment]::Center
        $format.LineAlignment = [System.Drawing.StringAlignment]::Center
        $textBrush = New-Object System.Drawing.SolidBrush($text)
        # 显式转为 RectangleF；否则 PowerShell 会匹配到 PointF 重载而抛出异常
        $textRect = New-Object System.Drawing.RectangleF($rect.X, $rect.Y, $rect.Width, $rect.Height)
        $graphics.DrawString($sender.TabPages[$index].Text, $sender.Font, $textBrush, $textRect, $format)
        $textBrush.Dispose()
        $format.Dispose()
    })

    $form.add_Resize({ & $script:LayoutWindow })
    $tabs.add_SelectedIndexChanged({
        & $script:LayoutWindow
        if ($script:Controls.Tabs.SelectedIndex -eq 1) { & $script:RefreshHostsState }
    })

    # ---------- 交互逻辑 ----------

    # 有效天数限制为 1..9999
    $textBoxDays.add_TextChanged({
        if ($script:DaysBusy) { return }
        $value = $script:Controls.TextBoxDays.Text
        if ($value -eq '') { return }
        if ($value -notmatch '^\d+$' -or [int]$value -gt $script:MaxDays -or [int]$value -lt 1) {
            $script:DaysBusy = $true
            $n = $script:MaxDays
            if ($value -match '^\d+$') {
                $n = [int]$value
                if ($n -gt $script:MaxDays) { $n = $script:MaxDays }
                if ($n -lt 1) { $n = 1 }
            }
            $script:Controls.TextBoxDays.Text = [string]$n
            $script:Controls.TextBoxDays.SelectionStart = $script:Controls.TextBoxDays.Text.Length
            $script:DaysBusy = $false
        }
    })

    # 启动后台采集。采集进行中时忽略本次请求；Force 为真时丢弃旧数据重新采集
    $script:StartDeviceRead = {
    param([bool]$Force = $false)

    if ($script:DevicePowerShell) {
        $script:Controls.LabelStatus.Text = '正在读取设备信息…'
        return
    }
    if (-not $Force -and $script:Uuids.Count -gt 0) {
        $script:Controls.TextBoxUuid.Text = ($script:Uuids -join "`r`n")
        $script:Controls.TextBoxFingerprint.Text = $script:Fingerprint
        $script:Controls.LabelStatus.Text = '已读取设备信息'
        return
    }

    $script:Controls.LabelStatus.Text = '正在读取设备信息…'
    $script:Controls.TextBoxUuid.Text = ''
    $script:Controls.TextBoxFingerprint.Text = ''
    $script:Uuids = @()
    $script:Fingerprint = ''
    $script:Controls.ButtonReload.Enabled = $false
    $script:Controls.ButtonGenerate.Enabled = $false
    $script:Controls.LabelStatus.Refresh()

    # 采集在独立线程执行；wmic / getmac 合计耗时数秒，
    # 在界面线程同步执行会阻塞消息循环，窗口在此期间无法拖动。
    $collector = New-DeviceCollectorScript -FunctionNames @(
        'Get-Md5Hex', 'Get-Sha1Hex', 'Test-PlaceholderValue',
        'Test-VirtualMac', 'Read-DiskSerial', 'Get-PhysicalMacs',
        'Get-DeviceInfo'
    )
    $script:DevicePowerShell = [powershell]::Create()
    $script:DevicePowerShell.AddScript($collector.ToString()) | Out-Null
    $script:DeviceHandle = $script:DevicePowerShell.BeginInvoke()

    # 定时器轮询 runspace 完成状态；完成后在界面线程读取结果并刷新控件
    $timer = New-Object System.Windows.Forms.Timer
    $timer.Interval = 200
    $script:DeviceTimer = $timer
    $timer.add_Tick({
        if (-not $script:DeviceHandle.IsCompleted) { return }
        $script:DeviceTimer.Stop()

        $device = $null
        try {
            $result = $script:DevicePowerShell.EndInvoke($script:DeviceHandle)
            if ($result -and $result.Count -gt 0) { $device = $result[0] }
        } catch { }
        $script:DevicePowerShell.Dispose()
        $script:DevicePowerShell = $null
        $script:DeviceHandle = $null

        $script:Uuids = @()
        $script:Fingerprint = ''
        if ($device) {
            $script:Uuids = @($device.Uuids)
            $script:Fingerprint = $device.Fingerprint
        }

        $script:Controls.TextBoxUuid.Text = ($script:Uuids -join "`r`n")
        $script:Controls.TextBoxFingerprint.Text = $script:Fingerprint
        if ($script:Uuids.Count -gt 0) {
            $script:Controls.LabelStatus.Text = '已读取设备信息'
        } else {
            $script:Controls.LabelStatus.Text = '未能读取设备信息'
        }
        $script:Controls.ButtonReload.Enabled = $true
        $script:Controls.ButtonGenerate.Enabled = $true

        $script:DeviceTimer.Dispose()
        $script:DeviceTimer = $null
        & $script:LayoutWindow
    })
    $timer.Start()
    }

    $buttonReload.add_Click({ & $script:StartDeviceRead -Force $true })

    $buttonGenerate.add_Click({
        if ($script:Uuids.Count -eq 0 -or $script:Fingerprint -eq '') {
            $script:Controls.LabelStatus.Text = '设备信息尚未读取完成'
            return
        }

        $days = 0
        if (-not [int]::TryParse($script:Controls.TextBoxDays.Text, [ref]$days)) { $days = $script:MaxDays }
        if ($days -lt 1) { $days = 1 }
        if ($days -gt $script:MaxDays) { $days = $script:MaxDays }
        $script:Controls.TextBoxDays.Text = [string]$days

        $script:Codes = New-ActivationCodes -Fingerprint $script:Fingerprint -Days $days
        $script:Controls.TextBoxResult.Text = Format-CodeOutput -Codes $script:Codes
        $script:Controls.LabelStatus.Text = ('已生成 ' + $script:Codes.Count + ' 条激活码')
    })

    # 切换 hosts 阻断状态。状态提示与「当前状态」均写在本页
    $buttonHosts.add_Click({
        $wantOn = -not (Test-HostsBlockActive)
        $script:Controls.ButtonHosts.Enabled = $false
        try {
            if ($wantOn) { $script:Controls.LabelHostsMessage.Text = '正在写入 hosts…' }
            else         { $script:Controls.LabelHostsMessage.Text = '正在移除阻断段…' }
            $script:Controls.LabelHostsMessage.Refresh()

            if (-not (Test-IsElevated)) {
                $script:Controls.LabelHostsMessage.Text = '正在请求管理员权限…'
                $script:Controls.LabelHostsMessage.Refresh()
            }

            $ok = Set-HostsBlock -Enabled $wantOn
            & $script:RefreshHostsState

            if ($ok) {
                if ($wantOn) { $script:Controls.LabelHostsMessage.Text = '已成功阻断' }
                else         { $script:Controls.LabelHostsMessage.Text = '已恢复联网' }
            } else {
                $reason = $script:LastElevateError
                if ($reason -eq 'cancel') {
                    $script:Controls.LabelHostsMessage.Text = '已取消授权'
                } elseif ($reason -eq 'timeout') {
                    $script:Controls.LabelHostsMessage.Text = '操作超时'
                } elseif ($reason -eq 'noelevate') {
                    $script:Controls.LabelHostsMessage.Text = '在线模式无法提权，请以管理员身份运行'
                } elseif ($reason -eq 'write') {
                    if ($wantOn) { $script:Controls.LabelHostsMessage.Text = '阻断失败：写入 hosts 未成功' }
                    else         { $script:Controls.LabelHostsMessage.Text = '恢复失败：写入 hosts 未成功' }
                } elseif ($reason -eq 'launch') {
                    $script:Controls.LabelHostsMessage.Text = '无法启动提权进程'
                } else {
                    if ($wantOn) { $script:Controls.LabelHostsMessage.Text = '阻断失败：无法写入 hosts' }
                    else         { $script:Controls.LabelHostsMessage.Text = '恢复失败：无法写入 hosts' }
                }
            }
        } catch {
            $script:Controls.LabelHostsMessage.Text = '操作异常：' + $_.Exception.Message
            & $script:RefreshHostsState
        } finally {
            $script:Controls.ButtonHosts.Enabled = $true
        }
    })

    & $script:LayoutWindow
    & $script:RefreshHostsState

    # 窗口显示后再启动采集；在 ShowDialog 之前读取会使界面冻结在未绘制的状态
    $form.add_Shown({
        & $script:LayoutWindow
        & $script:StartDeviceRead
    })

    [void]$form.ShowDialog()
    Stop-DeviceProcess

    $form.Dispose()
}

# ============================================================================
# 入口
# ============================================================================

# 子进程模式：只写 hosts，完成后立即退出
if ($HostsOn) {
    if (Add-HostsBlock) { exit 0 } else { exit 1 }
}
if ($HostsOff) {
    if (Remove-HostsBlock) { exit 0 } else { exit 1 }
}
if ($Headless) {
    Invoke-Headless
    exit 0
}

# 单实例限制：已有窗口存在时直接退出
$script:Mutex = New-Object System.Threading.Mutex $false, 'Local\NBLabCrack_SingleInstance'
if ($script:Mutex.WaitOne(0)) {
    try { Show-Gui }
    finally { $script:Mutex.ReleaseMutex(); $script:Mutex.Dispose() }
} else {
    exit 0
}

# 脚本正常结束，显式退出，避免残留控制台或消息泵
exit 0