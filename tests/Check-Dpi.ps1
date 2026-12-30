# Изолированный DPI корневого визуального элемента без изменения рабочего стола.
param([double]$Scale=1.5,[string]$Configuration='Release',[string]$AuditFile,[string]$Package,[string]$OutputFolder,[switch]$Sample)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName PresentationFramework
$dir=if($Package){(Resolve-Path $Package).Path}else{(Resolve-Path "$PSScriptRoot/../JsonConfigurator.UI/bin/x64/$Configuration/net10.0-windows").Path}
$folder=[IO.Directory]::CreateTempSubdirectory().FullName
[AppContext]::SetData('JsonConfigurator.SettingsRoot',$folder)
[AppContext]::SetData('APP_CONTEXT_BASE_DIRECTORY',"$dir\")
$a=[Reflection.Assembly]::LoadFrom("$dir/JsonConfigurator.dll")
[Windows.Application].GetFields([Reflection.BindingFlags]'Static,NonPublic')|Where-Object Name -Match 'resourceAssembly'|ForEach-Object {$_.SetValue($null,$a)}
$app=[JsonConfigurator.UI.App]::new()
$app.InitializeComponent()
$flags=[Reflection.BindingFlags]'Instance,NonPublic'
if($Sample){$AuditFile="$PSScriptRoot/../examples/InspectionPlan.sample.json"}
if(!$AuditFile){throw 'Укажите -Sample или -AuditFile с путём к КР'}
$file=Join-Path $folder 'InspectionPlan.sample.json'
if(!$Sample){$file=Join-Path $folder 'Копия КР.json'}
Copy-Item -LiteralPath $AuditFile -Destination $file
function Get-Visual($el,[type]$kind){
    if($el -is $kind){$el}
    for($i=0;$i -lt [Windows.Media.VisualTreeHelper]::GetChildrenCount($el);$i++){
        Get-Visual ([Windows.Media.VisualTreeHelper]::GetChild($el,$i)) $kind
    }
}
try{
$factor=$Scale
    $win=[JsonConfigurator.UI.MainWindow]::new()
    if($Sample){$win.GetType().GetMethod('ShowProfile',$flags).Invoke($win,@("$dir/Presets/InspectionPlan.json",$null,'',$false))}
    $editor=$win.FindName('FormHost').Content
    $d=$editor.GetType().GetField('session',$flags).GetValue($editor)
    $null=$d.Execute('formOpen',$file)
    if($Sample){
        $null=$d.Execute('tableView','')
        $null=$d.Execute('tableMove','{"action":"row","index":1}')
        $null=$d.Execute('tableMove','{"action":"scope","text":"tableRow"}')
    }
    $editor.GetType().GetMethod('RefreshForm',$flags).Invoke($editor,@())
    $win.GetType().GetMethod('UpdateCaptions',$flags).Invoke($win,@())
    if($Sample){$editor.FindName('Status').Text='InspectionPlan.sample.json'}
    $null=[Windows.Interop.WindowInteropHelper]::new($win).EnsureHandle()
    $root=$win.Content
    $win.Content=$null
    $root.Dispatcher.Invoke([Action]{},[Windows.Threading.DispatcherPriority]::ApplicationIdle)
    [Windows.Media.VisualTreeHelper]::SetRootDpi($root,[Windows.DpiScale]::new($factor,$factor))
    foreach($size in @([Windows.Size]::new(1240,805),[Windows.Size]::new(1174,650),[Windows.Size]::new(924,626))){
        $root.Measure($size)
        $root.Arrange([Windows.Rect]::new($size))
        $root.UpdateLayout()
        $root.Dispatcher.Invoke([Action]{},[Windows.Threading.DispatcherPriority]::ApplicationIdle)
        [Windows.Media.VisualTreeHelper]::SetRootDpi($root,[Windows.DpiScale]::new($factor,$factor))
        "root $([Windows.Media.VisualTreeHelper]::GetDpi($root).PixelsPerInchX) factor $factor"
        $root.UpdateLayout()
        $grid=$editor.FindName('Records')
        $root.Measure($size)
        $root.Arrange([Windows.Rect]::new($size))
        $dpi=[Windows.Media.VisualTreeHelper]::GetDpi($grid).PixelsPerInchX
        $bmp=[Windows.Media.Imaging.RenderTargetBitmap]::new([int]($size.Width*$factor),[int]($size.Height*$factor),96*$factor,96*$factor,[Windows.Media.PixelFormats]::Pbgra32)
        $bmp.Render($root)
        if($OutputFolder){
            $png=[Windows.Media.Imaging.PngBitmapEncoder]::new()
            $png.Frames.Add([Windows.Media.Imaging.BitmapFrame]::Create($bmp))
            $stream=[IO.File]::Create((Join-Path $OutputFolder "view-$dpi-$($size.Width).png"))
            try{$png.Save($stream)}finally{$stream.Dispose()}
        }
        "$Configuration $dpi dpi, $size, groups=$($editor.FindName('Groups').Items.Count), rows=$($grid.Items.Count), grid=$($grid.ActualHeight), preview=$($editor.FindName('Preview').ActualHeight)"
        $count=if($Sample){5}else{47}
        if($dpi -ne $factor*96 -or $editor.FindName('Groups').Items.Count -ne $count){throw 'DPI или группы'}
        if($grid.ActualHeight -lt 100 -or $editor.FindName('Preview').ActualHeight -lt 55){throw 'Недостаточно места для таблицы или текста JSON'}
        foreach($name in 'GroupAdd','RowAdd','RowRemove','PreviewButton','Tabs','GroupActions','Records','Preview'){
            $node=$editor.FindName($name)
            $pt=$node.TranslatePoint([Windows.Point]::new($node.ActualWidth,$node.ActualHeight),$root)
            if($node.ActualWidth -le 0 -or $node.ActualHeight -le 0 -or $pt.X -gt $size.Width+1 -or $pt.Y -gt $size.Height+1){throw "Границы $name"}
        }
        $combos=@(Get-Visual $editor.FindName('Fields') ([Windows.Controls.ComboBox]))
        if(!$combos.Count){throw 'Нет выпадающего списка'}
        foreach($combo in $combos){
            $texts=@(Get-Visual $combo ([Windows.Controls.TextBlock])|ForEach-Object Text)
            if($combo.SelectedItem.Label -and $texts -notcontains $combo.SelectedItem.Label){throw 'Вместо подписи отображается объект'}
        }
    }
    $d.Dispose()
}finally{[IO.File]::Delete($file);[IO.Directory]::Delete($folder)}