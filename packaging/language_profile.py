"""Merge only product-owned TIP entries into the existing Windows language list."""
import json

CURRENT='0804:{E7917D61-9CF4-5902-B472-CC3A5CCC784D}{E1358019-E9EB-5647-B639-1375247AE42A}'
OWNED={CURRENT,
       '0804:{A18CBB69-FC20-5732-9319-73F567E2E034}{C9183C0E-2400-5025-95FC-8E29B9764C1F}',
       '0804:{CD690A2E-153A-533F-81B1-784C5207D1C2}{81A75536-607A-5AB3-A62D-3B3BDED0726B}',
       '0804:{386CF5F8-2AC3-5FF5-84FD-AE4A321D8194}{3D3AA6BB-FF5D-5BBD-AE30-99CE8A6A94EA}',
       '0804:{1D31BF35-F1B8-4352-980E-B337264D82FB}{49504670-200C-4A58-9A4F-72B7DC6CFBA2}',
}

def merge(current,before=None):
    result=[{'tag':row['tag'],'tips':[tip for tip in row['tips'] if tip.upper() not in OWNED]} for row in current]
    if before is None:
        target=next((row for row in result if row['tag'].lower().startswith('zh-hans')),None)
        if target is None:target={'tag':'zh-Hans-CN','tips':[]};result.append(target)
        target['tips'].append(CURRENT)
    else:
        for previous in before:
            owned=[(i,tip) for i,tip in enumerate(previous['tips']) if tip.upper() in OWNED]
            if not owned:continue
            target=next((row for row in result if row['tag']==previous['tag']),None)
            if target is None:continue # Do not restore a language the user removed.
            for index,tip in owned:
                if tip not in target['tips']:target['tips'].insert(min(index,len(target['tips'])),tip)
    return result

def inspect(powershell):
    text=powershell("$bihuaLanguages=Get-WinUserLanguageList;ConvertTo-Json -Depth 4 -Compress -InputObject @($bihuaLanguages|ForEach-Object {@{tag=$_.LanguageTag;tips=@($_.InputMethodTips)}})")
    return json.loads(text)

def default_tip():
    # Get-WinDefaultInputMethodOverride throws E_FAIL when Windows retains an
    # unavailable TIP. Read its exact current-user value for lossless rollback.
    import winreg
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER,r'Control Panel\International\User Profile') as key:
            return winreg.QueryValueEx(key,'InputMethodOverride')[0]
    except FileNotFoundError:return ''

def project_default(powershell,install):
    if install:powershell("Set-WinDefaultInputMethodOverride -InputTip '"+CURRENT+"'")
    elif default_tip().upper() in OWNED:
        powershell("$fallback=Get-WinUserLanguageList|ForEach-Object {$_.InputMethodTips}|Select-Object -First 1;if($fallback){Set-WinDefaultInputMethodOverride -InputTip $fallback}else{Set-WinDefaultInputMethodOverride}")

def apply(powershell,before=None):
    original=inspect(powershell);desired=merge(original,before)
    if desired==original:
        project_default(powershell,before is None)
        return original
    encoded=json.dumps(desired,ensure_ascii=True).replace("'","''")
    # Keep the original WinUserLanguage objects and all metadata. Modify only
    # the InputMethodTips collections; never replace the user's language list.
    script="$bihuaDesired=ConvertFrom-Json '"+encoded+"';$bihuaLanguages=Get-WinUserLanguageList;"
    script+="foreach($row in $bihuaDesired){$item=$bihuaLanguages|Where-Object {$_.LanguageTag -eq $row.tag}|Select-Object -First 1;if(-not $item){$new=New-WinUserLanguageList $row.tag;$item=$new[0];$bihuaLanguages.Add($item)};$item.InputMethodTips.Clear();foreach($tip in $row.tips){$item.InputMethodTips.Add([string]$tip)}};Set-WinUserLanguageList $bihuaLanguages -Force"
    powershell(script)
    actual=inspect(powershell)
    if actual!=desired:raise RuntimeError('Windows 输入法语言清单未按预期更新，保留诊断以便重试')
    project_default(powershell,before is None)
    return actual
