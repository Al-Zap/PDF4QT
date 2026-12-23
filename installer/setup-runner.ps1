# MIT License
#
# Copyright (c) 2018-2026 Jakub Melka and Contributors
#
# Permission is hereby granted, free of charge, to any person obtaining a copy
# of this software and associated documentation files (the "Software"), to deal
# in the Software without restriction, including without limitation the rights
# to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
# copies of the Software, and to permit persons to whom the Software is
# furnished to do so, subject to the following conditions:
#
# The above copyright notice and this permission notice shall be included in all
# copies or substantial portions of the Software.
#
# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
# IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
# AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
# OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
# SOFTWARE.

# Sets up the self-hosted GitHub Actions runner of the Windows build on a PC (see RUNNER.md). Run it as an
# administrator with a registration token of the repository:
#   gh api -X POST repos/<owner>/<repository>/actions/runners/registration-token --jq .token
# It can be run again: installed tools are kept, the runner is registered again (--replace).
# PowerShell 7 (pwsh) is needed.

param(
    [Parameter(Mandatory = $true)][string]$Token,
    [string]$Repository = 'https://github.com/Al-Zap/PDF4QT-Private',
    [string]$RunnerName = 'mapusaurus',
    [string]$Root = 'C:\actions-runner',
    [string]$User = 'pdf4qt-runner',
    [string]$RunnerVersion = '2.339.1',
    [string]$LogFile = ''
)

$ErrorActionPreference = 'Stop'
if ($LogFile) { Start-Transcript -Path $LogFile -Force | Out-Null }

$principal = [Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'Run the script as an administrator' }

function Install-Package([string]$Id, [string[]]$Arguments) {
    Write-Host "Installing $Id"
    winget install --id $Id -e --silent --accept-package-agreements --accept-source-agreements @Arguments
    # 0 = installed, -1978335189 = already installed and no update available
    if ($LASTEXITCODE -ne 0 -and $LASTEXITCODE -ne -1978335189) { throw "Installation of $Id failed ($LASTEXITCODE)" }
}

# Long paths, vcpkg builds in deep directories
Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\FileSystem' -Name LongPathsEnabled -Value 1

# Tools of the windows-2022 image used by windows-build.yml
Install-Package 'Microsoft.VisualStudio.2022.BuildTools' @('--override', '--quiet --wait --norestart --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended')
Install-Package 'JRSoftware.InnoSetup' @('--scope', 'machine')
Install-Package 'Ninja-build.Ninja' @('--scope', 'machine')
Install-Package '7zip.7zip' @('--scope', 'machine')
Install-Package 'Python.Python.3.13' @('--scope', 'machine', '--override', '/quiet InstallAllUsers=1 PrependPath=1 Include_launcher=0')

# Standard account of the runner: the builds, the tests (they change the settings of the applications) and the
# installer test (installs and uninstalls PDF4QT for the user) never touch the account of the user of the PC
# Random password of 32 characters (PowerShell 7 has no System.Web), with all classes of characters for the policy
$alphabet = 'ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789'
$bytes = [System.Security.Cryptography.RandomNumberGenerator]::GetBytes(32)
$password = 'Aa1!' + -join ($bytes | ForEach-Object { $alphabet[$_ % $alphabet.Length] })
$secure = ConvertTo-SecureString $password -AsPlainText -Force
if (Get-LocalUser -Name $User -ErrorAction SilentlyContinue) {
    Set-LocalUser -Name $User -Password $secure
} else {
    New-LocalUser -Name $User -Password $secure -PasswordNeverExpires -AccountNeverExpires -Description 'GitHub Actions runner of the PDF4QT builds' | Out-Null
}

New-Item -ItemType Directory -Force $Root | Out-Null
Set-Location $Root
if (-not (Test-Path (Join-Path $Root 'config.cmd'))) {
    $zip = Join-Path $Root 'runner.zip'
    Invoke-WebRequest "https://github.com/actions/runner/releases/download/v$RunnerVersion/actions-runner-win-x64-$RunnerVersion.zip" -OutFile $zip
    Expand-Archive $zip -DestinationPath $Root -Force
    Remove-Item $zip
}

# PATH of the jobs: Git Bash before C:\Windows\System32 (bash.exe of WSL), 7-Zip, Ninja, Python
$machinePath = [Environment]::GetEnvironmentVariable('Path', 'Machine')
$prefix = @('C:\Program Files\Git\bin', 'C:\Program Files\7-Zip', 'C:\Program Files\WinGet\Links') -join ';'
Set-Content -Path (Join-Path $Root '.env') -Value "PATH=$prefix;$machinePath" -Encoding ascii

icacls $Root /grant "${User}:(OI)(CI)M" /T | Out-Null

& .\config.cmd --unattended --url $Repository --token $Token --name $RunnerName --labels $RunnerName --work _w --runasservice --windowslogonaccount ".\$User" --windowslogonpassword $password --replace
if ($LASTEXITCODE -ne 0) { throw "Registration of the runner failed ($LASTEXITCODE)" }

Get-Service 'actions.runner.*' | Format-Table Name, Status
if ($LogFile) { Stop-Transcript | Out-Null }
