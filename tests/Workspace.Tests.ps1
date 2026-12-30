# Независимые сеансы главного окна. Проверяет состояние до закрытия, включая скрытый черновик.
param([ValidateSet('Debug','Release')]$Configuration='Debug')
$ErrorActionPreference='Stop'
$dir=(Resolve-Path "$PSScriptRoot/../JsonConfigurator.UI/bin/x64/$Configuration/net10.0-windows").Path
[void][Reflection.Assembly]::LoadFrom("$dir/JsonConfigurator.Interop.dll")
$free=[JsonConfigurator.Interop.NativeDocument]::new()
$form=[JsonConfigurator.Interop.NativeDocument]::new()
$file=[IO.Path]::GetTempFileName()
function Assert-Modified($session,[bool]$expected){
    if(($session.Execute('modified','') -eq '1') -ne $expected){throw 'Неверный признак изменений'}
}
try {
    $null=$free.Execute('init','{}')
    $null=$form.Execute('formPreset',"$dir/Presets/ParameterAudit.json")
    Assert-Modified $free $false
    Assert-Modified $form $false
    $null=$form.Execute('tableBegin','{"kind":"group"}')
    Assert-Modified $form $true
    $null=$form.Execute('tableCancel','')
    Assert-Modified $form $false
    $null=$form.Execute('formInput','{"values":{"/name":"Черновик"}}')
    Assert-Modified $form $true
    $null=$free.Execute('edit','{"action":"toggle"}')
    Assert-Modified $free $true
    $null=$free.Execute('save',$file)
    Assert-Modified $free $false
    $null=$form.Execute('tableApply','')
    Assert-Modified $form $true
    $null=$free.Execute('undo','')
    Assert-Modified $free $true
    if($form.Execute('read','/name') -cne '"Черновик"'){throw 'Смешение сеансов'}
    $null=$form.Execute('undo','')
    Assert-Modified $form $false
    $null=$free.Execute('newFree','array')
    Assert-Modified $free $false
    # При ошибке подтверждённой замены поля и черновик должны остаться в том же сеансе.
    $null=$form.Execute('formInput','{"values":{"/name":"Скрытая правка"}}')
    $before=$form.Execute('tableView','')
    [IO.File]::WriteAllText($file,'{')
    try {
        $null=$form.Execute('formReplace',$file)
        throw 'Некорректный файл принят'
    } catch [FormatException] {}
    if($before -cne $form.Execute('tableView','')){throw 'Изменён черновик после ошибки'}
    $null=$form.Execute('formReset','')
    Assert-Modified $form $false
    if(($form.Execute('tableView','')|ConvertFrom-Json).staged){throw 'Остался старый черновик'}
    "Sessions $Configuration OK"
} finally {
    $free.Dispose()
    $form.Dispose()
    Remove-Item -LiteralPath $file
}
