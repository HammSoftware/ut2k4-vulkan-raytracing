// SPDX-License-Identifier: MPL-2.0
// UE2 diffuse bitmaps have no roughness channel. Restrict the extra RTGI
// lobe to identifiable surface names, leaving composite atlases and skins
// on the legacy path. No guessing from pixel colour or texture dimensions.
static utvk::Finish architecturalFinish(const wchar_t* name){
    using F=utvk::Finish;
    wchar_t tag[80];
    size_t n=0;
    for(;name[n]&&n<79;++n){
        auto c=name[n];
        tag[n]=(c>=L'A'&&c<=L'Z')?wchar_t(c+32):c;
    }
    tag[n]=0;
    auto has=[&](const wchar_t* part){return wcsstr(tag,part)!=nullptr;};
    if(has(L"shadow")||has(L"mask")||has(L"decal")||has(L"light")||has(L"bump"))return F::None;
    if(has(L"fliese")||has(L"tile")||has(L"glasur")||has(L"email")||has(L"keramik")||
       has(L"feinstein")||has(L"sanitaer")||has(L"porcelain")||has(L"terracotta"))return F::Tile;
    if(has(L"glass")||has(L"glas")||has(L"scheibe"))return F::Glass;
    if(has(L"wood")||has(L"plank")||has(L"holz")||has(L"laminat")||has(L"furnier")||
       has(L"ahorn")||has(L"nussbaum")||has(L"eiche")||has(L"esche")||has(L"rauchnuss"))return F::Wood;
    if(has(L"metal")||has(L"steel")||has(L"chrome")||has(L"alumin")||has(L"messing")||
       has(L"stahl")||has(L"beschlag")||has(L"riffeltritt")||has(L"schliff"))return F::Metal;
    return F::None;
}
