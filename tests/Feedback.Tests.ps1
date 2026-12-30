# Проверка форм через тот же мост, что использует WPF.
param([ValidateSet('Debug','Release')]$Configuration='Debug')
$ErrorActionPreference='Stop'
$folder=Join-Path $PSScriptRoot "../JsonConfigurator.UI/bin/x64/$Configuration/net10.0-windows"
[Reflection.Assembly]::LoadFrom((Resolve-Path "$folder/JsonConfigurator.Interop.dll").Path) | Out-Null
$file=[IO.Path]::GetTempFileName()
$d=[JsonConfigurator.Interop.NativeDocument]::new()
function Expect-Failure($command,$argument) {
    try { $d.Execute($command,$argument) } catch [FormatException] { return }
    throw "Не отклонено $command"
}
try {
    function Assert-Message($rows,$path,$pattern) {
        $row=@($rows | Where-Object path -ceq $path)
        if ($row.Count -ne 1 -or $row[0].error -notmatch $pattern) { throw "$path — ожидалось $pattern, получено $($row.error)" }
    }
    function Assert-Issues($rows, $paths) {
        $summary=$rows[0]
        if ($summary.issueCount -ne $summary.issues.Count -or $summary.issueCount -ne $paths.Count) { throw 'Количество ошибок' }
        for ($i=0; $i -lt $paths.Count; $i++) {
            $issue=$summary.issues[$i]
            if ($issue.path -cne $paths[$i] -or $issue.target -cnotin $rows.path -or !$issue.message) { throw "Цель $i" }
        }
    }
    $preset=(Resolve-Path "$folder/Presets/Order.json").Path
    $rows=$d.Execute('formPreset',$preset) | ConvertFrom-Json
    Assert-Message $rows '/qty' '^$'
    Assert-Issues $rows @()
    $rows=$d.Execute('formFeedback','{"values":{"/qty":"-","/price":"x"}}') | ConvertFrom-Json
    Assert-Issues $rows @('/qty','/price')
    Assert-Message $rows '/qty' 'целое'
    Assert-Message $rows '/price' 'целое'
    if ($d.Execute('canUndo','') -or $d.Execute('read','/qty') -ne '2') {throw 'Диагностика меняет данные'}
    $rows=($d.Execute('formInput','{"values":{"/qty":"0","/price":"-1","/delivery":"true"}}') | ConvertFrom-Json).rows
    Assert-Message $rows '/qty' 'Минимальное'
    Assert-Message $rows '/qty' 'Доставка'
    Assert-Issues $rows @('/qty','/qty','/price','/address')
    if ($rows[0].issues[3].focus -ne 'enable') { throw 'Включение' }
    Assert-Message $rows '/price' 'Минимальное'
    Assert-Message $rows '/address' 'обязательное'
    $rows=($d.Execute('formInput','{"values":{"/price":"100"}}') | ConvertFrom-Json).rows
    Assert-Message $rows '/price' '^$'
    Assert-Message $rows '/qty' 'Доставка'
    $rows=($d.Execute('formInput','{"values":{"/qty":"6"}}') | ConvertFrom-Json).rows
    Assert-Message $rows '/limit' 'бюджет'
    Expect-Failure save $file
    $null=$d.Execute('formEdit','{"action":"enable","path":"/address","values":{}}')
    $rows=($d.Execute('formInput','{"values":{"/delivery":"false"}}') | ConvertFrom-Json).rows
    if ($rows[0].issues[0].target -ne '' -or $rows[0].issues[0].focus -ne 'group') { throw 'Скрытая цель' }
    Assert-Issues $rows @('/address','/limit')
    Assert-Message $rows '' '/address'
    $null=$d.Execute('undo','')
    Assert-Message ($d.Execute('view','') | ConvertFrom-Json) '/address' 'символов'
    $d.Dispose()
    $d=[JsonConfigurator.Interop.NativeDocument]::new()
    Set-Content $file ((Get-Content -Raw $preset).Replace('"target": "limit"','"target": "bad"'))
    Expect-Failure formPreset $file
    $rows=$d.Execute('formPreset',(Resolve-Path "$folder/Presets/Export.json").Path) | ConvertFrom-Json
    if ($rows[0].issues[0].focus -ne 'add') { throw 'Массив' }
    Assert-Message $rows '/files' 'элементов'
    $null=$d.Execute('formEdit','{"action":"add","path":"/files","values":{}}')
    $rows=$d.Execute('view','') | ConvertFrom-Json
    Assert-Message $rows '/files/0/name' 'символов'
    $rows=($d.Execute('formInput','{"values":{"/files/0/name":"Имя","/files/0/copies":"11"}}') | ConvertFrom-Json).rows
    Assert-Message $rows '/files/0/copies' '10'
    Assert-Message $rows '/files/0/name' '^$'
    $null=$d.Execute('formEdit','{"action":"add","path":"/files","values":{}}')
    Assert-Issues ($d.Execute('view','') | ConvertFrom-Json) @('/files/0/copies','/files/1/name')
    $null=$d.Execute('formEdit','{"action":"remove","path":"/files/0","values":{}}')
    Assert-Issues ($d.Execute('view','') | ConvertFrom-Json) @('/files/0/name')
    $null=$d.Execute('undo','')
    Assert-Issues ($d.Execute('view','') | ConvertFrom-Json) @('/files/0/copies','/files/1/name')
    "Feedback $Configuration OK"
} finally { $d.Dispose(); Remove-Item -LiteralPath $file }

