# The distinct unresolved symbols of C:\vccself\link.log (bench/msvc-link-self.ps1), most referenced first.
Get-Content C:\vccself\link.log | Select-String 'unresolved external symbol' |
    ForEach-Object { ($_ -split 'unresolved external symbol ')[1] } |
    Group-Object | Sort-Object Count -Descending | Select-Object -First 60 |
    ForEach-Object { "$($_.Count) $($_.Name)" }
