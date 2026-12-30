param([string]$Configuration,[string]$AuditFile,[int]$Count=3)
$ErrorActionPreference='Stop'
$dir=(Resolve-Path "$PSScriptRoot/../JsonConfigurator.UI/bin/x64/$Configuration/net10.0-windows").Path
[void][Reflection.Assembly]::LoadFrom("$dir/JsonConfigurator.Interop.dll")
$d=[JsonConfigurator.Interop.NativeDocument]::new()
$file=[IO.Path]::GetTempFileName()
function Measure-Action($cmd,$body,$n,$label=$cmd){
    $times=foreach($i in 1..$n){
        $arg=$body.Replace('INDEX',[string]($i%2))
        $sw=[Diagnostics.Stopwatch]::StartNew()
        $null=$d.Execute($cmd,$arg)
        $sw.Elapsed.TotalMilliseconds
    }
    "$Configuration $label ms: $([math]::Round(($times|Measure-Object -Average).Average,2))"
}
try{
Copy-Item -LiteralPath $AuditFile -Destination $file -Force
$null=$d.Execute('formPreset',"$dir/Presets/ParameterAudit.json")
Measure-Action formOpen $file $Count
Measure-Action tableView '' $Count
Measure-Action tableMove '{"action":"search","text":"INDEX"}' $Count search
$null=$d.Execute('tableMove','{"action":"search","text":""}')
Measure-Action tableMove '{"action":"scope","text":"document"}' $Count preview
Measure-Action tableMove '{"action":"group","index":INDEX}' $Count
$null=$d.Execute('tableMove','{"action":"group","index":0}')
Measure-Action formInput '{"values":{"/groups/0/name":"Группа INDEX"},"typing":true,"tableView":true}' $Count
Measure-Action tableApply '' 1
}finally{$d.Dispose();Remove-Item -LiteralPath $file}
