# Every offline test at the same time, up to about 4 minutes. No real radio involved:
# the HL2 and ANAN tests use simulated radios on 127.0.0.1. Exit 0 = all passed.
$logs = Join-Path $PSScriptRoot '..\build-engine\test-logs'
New-Item -ItemType Directory -Force $logs | Out-Null
$tests = @('sched', 'pipeline', 'tx', 'txsession', 'upload', 'query', 'level', 'band') | ForEach-Object { @{ Name = $_; Cmd = "$_-selftest.cmd"; Arg = '' } }
$tests += @('tune', 'cal', 'swr', 'rx', 'wspr', 'slowstart') | ForEach-Object { @{ Name = "hl2-$_"; Cmd = 'hl2-selftest.cmd'; Arg = $_ } }
$tests += @('tune', 'cal', 'meter', 'over', 'swr', 'rx', 'wspr') | ForEach-Object { @{ Name = "anan-$_"; Cmd = 'anan-selftest.cmd'; Arg = $_ } }
$running = foreach ($t in $tests) {
    $log = Join-Path $logs "$($t.Name).log"
    $p = Start-Process cmd.exe -ArgumentList '/c', "`"`"$PSScriptRoot\$($t.Cmd)`" $($t.Arg) > `"$log`" 2>&1`"" -PassThru -WindowStyle Hidden
    $null = $p.Handle          # keeps ExitCode available
    @{ Name = $t.Name; Process = $p; Log = $log }
}
$bad = 0
foreach ($r in $running) {
    $r.Process.WaitForExit()
    $fails = @(Select-String -Path $r.Log -Pattern 'FAIL' -CaseSensitive).Count
    $ok = $r.Process.ExitCode -eq 0 -and $fails -eq 0
    if (-not $ok) { $bad++ }
    '{0,-12} {1}  (exit {2}, {3} FAIL lines)' -f $r.Name, $(if ($ok) { 'pass' } else { 'FAILED' }), $r.Process.ExitCode, $fails
}
exit $bad
