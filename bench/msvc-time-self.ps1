# Time vxx-self.exe (bench/msvc-link-self.ps1) on small inputs, natively: seconds, peak working set, exit code.
Set-Location C:\vccself
Set-Content -Path C:\vccself\f.c -Value "int f(int x){return x+1;}`nint g(int x){return f(x)*2;}`nint h(int x){return g(x)+f(x);}"
function Time($label, $arguments) {
    $start = Get-Date
    $p = Start-Process -FilePath C:\vccself\vxx-self.exe -ArgumentList $arguments -PassThru -NoNewWindow -RedirectStandardError C:\vccself\err.txt -RedirectStandardOutput C:\vccself\out.txt
    $peak = 0
    while (-not $p.HasExited) {
        $p.Refresh()
        if ($p.PeakWorkingSet64 -gt $peak) { $peak = $p.PeakWorkingSet64 }
        Start-Sleep -Milliseconds 50
    }
    "{0}: {1:N2} s, peak {2:N0} MB, exit {3}, threads cpu {4:N1} s" -f $label, ((Get-Date) - $start).TotalSeconds, ($peak / 1MB), $p.ExitCode, $p.TotalProcessorTime.TotalSeconds
}
Time '-c f.c -O0' @('-c', '-O0', 'C:\vccself\f.c', '-o', 'C:\vccself\f.obj')
Time '-c f.c -O0 -j1' @('-c', '-O0', '-j1', 'C:\vccself\f.c', '-o', 'C:\vccself\f.obj')
Time '-S f.c -O0' @('-S', '-O0', 'C:\vccself\f.c', '-o', 'C:\vccself\f.s')
