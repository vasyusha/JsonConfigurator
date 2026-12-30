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
    $preset=(Resolve-Path "$folder/Presets/Order.json").Path
    $null=$d.Execute('formPreset',$preset)
    Expect-Failure formInput '{"values":{"/qty":"-"},"typing":true}'
    if ($d.Execute('canUndo','')) { throw 'Ошибочный ввод создал ревизию' }
    foreach ($n in 3,35,354) {
        $snapshot=$d.Execute('formInput',(@{typing=$true;values=@{'/qty'="$n"}}|ConvertTo-Json)) | ConvertFrom-Json
        $data=$snapshot.preview | ConvertFrom-Json
        $sum=($snapshot.rows | Where-Object path -eq '/total').value
        if ($data.qty -ne $n -or $data.total -ne 100*$n -or $sum -ne "$($data.total)") { throw 'Несогласованный снимок' }
    }
    Expect-Failure formInput '{"values":{"/qty":""},"typing":true}'
    if ($d.Execute('read','/qty') -ne '354') { throw 'Потеря значения' }
    $null=$d.Execute('undo','')
    if ($d.Execute('read','/total') -ne '200' -or $d.Execute('canUndo','')) { throw 'Серия ввода' }
    $null=$d.Execute('formInput','{"values":{"/qty":"4"},"typing":true}')
    $null=$d.Execute('formEndInput','')
    $null=$d.Execute('formInput','{"values":{"/qty":"5"},"typing":true}')
    $null=$d.Execute('undo','')
    if ($d.Execute('read','/qty') -ne '4') { throw 'Граница серии' }
    $snapshot=$d.Execute('formInput','{"values":{"/delivery":"true"}}') | ConvertFrom-Json
    if ($snapshot.rows.title -notcontains 'Адрес *' -or !($snapshot.preview | ConvertFrom-Json).delivery) { throw 'Условие' }
    Expect-Failure formInput '{"values":{"/total":"999"}}'
    Expect-Failure save $file
    $snapshot=$d.Execute('formInput','{"values":{"/delivery":"false"}}') | ConvertFrom-Json
    if ($snapshot.rows.path -contains '/address') { throw 'Скрытие' }
    $null=$d.Execute('save',$file)
    if ((Get-Content -Raw $file | ConvertFrom-Json).total -ne 400) { throw 'Сохранение' }
    "Live input $Configuration OK"
} finally { $d.Dispose(); Remove-Item -LiteralPath $file }

