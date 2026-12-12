# Sample vpp-self.exe compiling a small C file: links C:\sample.obj (bench/msvc-sample.cpp) and writes C:\vccself\samples.txt.
$vcvars = "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
Set-Location C:\vccself
cmd /c "`"$vcvars`" > nul && link /nologo /OUT:sampler.exe C:\sample.obj msvcrt.lib vcruntime.lib ucrt.lib kernel32.lib user32.lib C:\vccself\msvc\libvccrt.a > sampler.log 2>&1"
Set-Content -Path C:\vccself\f.c -Value "int f(int x){return x+1;}`nint g(int x){return f(x)*2;}"
.\sampler.exe C:\vccself\vpp-self.exe -c -O0 -j1 C:\vccself\f.c -o C:\vccself\f.obj | Set-Content samples.txt
(Get-Content samples.txt -TotalCount 1)
