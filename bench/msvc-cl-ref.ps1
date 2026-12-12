$names = 'block-storage-reuse','dcl.align-unscoped-enum','derived-nested-local','old-alignas-layout','old-anonymous-members','old-empty-member-copy','tail-padding','gnu-vector-operators','old-builtin-bit-count','old-class-templates','temp.friend.namespace-qualified-template','vir-direct-long-double-unsigned'
$vcvars = "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
cmd /c "`"$vcvars`" >nul && set" | ForEach-Object { if ($_ -match '^([^=]+)=(.*)$') { Set-Item "env:$($matches[1])" $matches[2] } }
mkdir C:\clref -Force | Out-Null; Set-Location C:\clref
foreach ($n in $names) {
  Remove-Item "$n.exe" -ErrorAction SilentlyContinue
  $out = cl /nologo /std:c++20 /EHsc /w /Fe:$n.exe "Z:\src\test\cxx\run\$n.cpp" 2>&1 | Select-String 'error' | Select-Object -First 1
  if (Test-Path "$n.exe") { & ".\$n.exe" *> $null; "$n cl-exit $LASTEXITCODE" } else { "$n cl-failed: $out" }
}
