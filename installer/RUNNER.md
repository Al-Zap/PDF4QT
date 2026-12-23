# Windows build runner

The code of this fork is in the private repository Al-Zap/PDF4QT-Private. GitHub's hosted Windows runners
are billed for private repositories (about 10,000 build minutes a month at the pace of December 2026), so the
Windows build ([windows-build.yml](../.github/workflows/windows-build.yml)) and the installer check
([installer-check.yml](../.github/workflows/installer-check.yml)) run on a self-hosted runner on the PC
Mapusaurus. Builds wait while the PC is off and start when it is on again.

## Setup

[setup-runner.ps1](setup-runner.ps1), run once as an administrator with a registration token of the repository:

```
gh api -X POST repos/Al-Zap/PDF4QT-Private/actions/runners/registration-token --jq .token
pwsh -ExecutionPolicy Bypass -File installer\setup-runner.ps1 -Token <token>
```

It installs what the windows-2022 image of GitHub has and the build needs (Visual Studio 2022 Build Tools with
the C++ workload, Inno Setup 6, Ninja, 7-Zip, Python), enables long paths, creates the standard Windows account
`pdf4qt-runner` and registers the runner `mapusaurus` (labels `self-hosted`, `windows`, `mapusaurus`) as a
service running under that account in `C:\actions-runner`. The account keeps the builds away from the user of
the PC: the tests change the settings of the applications and the installer test installs and uninstalls
PDF4QT for its user, which would otherwise be the installed editor of the user. The PATH of the jobs is in
`C:\actions-runner\.env` (Git Bash first, `C:\Windows\System32\bash.exe` is WSL). The script can be run again.

## Rules

- Code of a fork never runs on the PC: both workflows skip pull requests from other repositories.
- The releases are published to the public repository Al-Zap/PDF4QT-Releases, which holds only the installers,
  because the editor checks for updates without a GitHub sign-in. The job needs the secret `RELEASES_TOKEN`: a
  fine-grained token of the owner limited to that repository with Contents read and write. The release notes
  do not list the changes, the commit messages can name customers.
- The build number is the run number plus `BUILD_NUMBER_OFFSET` of windows-build.yml (1000), above the last
  build of the old public repository al-zap/pdf4qt, so the installed editors see the new builds as newer.
