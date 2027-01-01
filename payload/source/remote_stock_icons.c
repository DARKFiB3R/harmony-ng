#include "remote_stock_icons.h"
#include <string.h>
#include <ctype.h>
#include <stdlib.h>

static const char *const s_stock_icon_paths[910] = {
    NULL, /* 0: None / invalid */
    "/opt/luadraws/appscommon/asset/numpad/0.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/013A19AA-DFB1-40E8-80A3-773C7A0AE986.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/013A19AA-DFB1-40E8-80A3-773C7A0AE986_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/013A19AA-DFB1-40E8-80A3-773C7A0AE986_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/01D34356-613C-45F3-935D-4BF763AE4F4B.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/01D34356-613C-45F3-935D-4BF763AE4F4B_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/01D34356-613C-45F3-935D-4BF763AE4F4B_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/053FA80A-458F-4EA9-85E5-B2F7DB1C7052.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/053FA80A-458F-4EA9-85E5-B2F7DB1C7052_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/053FA80A-458F-4EA9-85E5-B2F7DB1C7052_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/085A8031-090D-4052-BB5F-C7809DCE8665.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/085A8031-090D-4052-BB5F-C7809DCE8665_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/085A8031-090D-4052-BB5F-C7809DCE8665_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/0D75B8C1-3EE5-40C2-995E-34C8ADEDAAA4.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/0D75B8C1-3EE5-40C2-995E-34C8ADEDAAA4_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/0D75B8C1-3EE5-40C2-995E-34C8ADEDAAA4_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/0DF1488A-EEDB-40EC-8BC7-B87E16E13DC2.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/0DF1488A-EEDB-40EC-8BC7-B87E16E13DC2_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/0DF1488A-EEDB-40EC-8BC7-B87E16E13DC2_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/0E588723-18DA-4DF7-978F-0306F601FE28.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/0E588723-18DA-4DF7-978F-0306F601FE28_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/0E588723-18DA-4DF7-978F-0306F601FE28_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/0F40F257-68C8-4F24-9561-3CB3441DA395.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/0F40F257-68C8-4F24-9561-3CB3441DA395_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/0F40F257-68C8-4F24-9561-3CB3441DA395_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperDevice/1.png",
    "/opt/luadraws/appscommon/asset/juniperDevice/10.png",
    "/opt/luadraws/appscommon/test/favorites/100.png",
    "/opt/luadraws/appscommon/asset/commands/101.png",
    "/opt/luadraws/appscommon/asset/commands/104.png",
    "/opt/luadraws/appscommon/asset/commands/105.png",
    "/opt/luadraws/appscommon/asset/commands/106.png",
    "/opt/luadraws/appscommon/test/favorites/111.png",
    "/opt/luadraws/appscommon/asset/commands/112.png",
    "/opt/luadraws/appscommon/asset/commands/113.png",
    "/opt/luadraws/appscommon/asset/commands/114.png",
    "/opt/luadraws/appscommon/asset/commands/115.png",
    "/opt/luadraws/appscommon/asset/commands/116.png",
    "/opt/luadraws/appscommon/test/favorites/117.png",
    "/opt/luadraws/appscommon/test/favorites/118.png",
    "/opt/luadraws/appscommon/test/favorites/119.png",
    "/opt/luadraws/appscommon/test/favorites/120.png",
    "/opt/luadraws/appscommon/test/favorites/121.png",
    "/opt/luadraws/appscommon/asset/footer/123.png",
    "/opt/luadraws/appscommon/asset/commands/125.png",
    "/opt/luadraws/appscommon/asset/commands/127.png",
    "/opt/luadraws/appscommon/asset/commands/128.png",
    "/opt/luadraws/appscommon/asset/commands/130.png",
    "/opt/luadraws/appscommon/asset/commands/131.png",
    "/opt/luadraws/appscommon/test/favorites/134.png",
    "/opt/luadraws/appscommon/asset/commands/135.png",
    "/opt/luadraws/appscommon/asset/commands/14.png",
    "/opt/luadraws/appscommon/test/favorites/140.png",
    "/opt/luadraws/appscommon/asset/commands/141.png",
    "/opt/luadraws/appscommon/asset/commands/142.png",
    "/opt/luadraws/appscommon/asset/commands/143.png",
    "/opt/luadraws/appscommon/asset/commands/144.png",
    "/opt/luadraws/appscommon/asset/commands/145.png",
    "/opt/luadraws/appscommon/asset/commands/147.png",
    "/opt/luadraws/appscommon/asset/commands/149.png",
    "/opt/luadraws/appscommon/asset/commands/150.png",
    "/opt/luadraws/appscommon/test/favorites/153.png",
    "/opt/luadraws/appscommon/asset/commands/158.png",
    "/opt/luadraws/appscommon/asset/commands/159.png",
    "/opt/luadraws/appscommon/asset/juniperDevice/16.png",
    "/opt/luadraws/appscommon/asset/commands/160.png",
    "/opt/luadraws/appscommon/asset/commands/161.png",
    "/opt/luadraws/appscommon/asset/commands/162.png",
    "/opt/luadraws/appscommon/asset/commands/163.png",
    "/opt/luadraws/appscommon/asset/commands/166.png",
    "/opt/luadraws/appscommon/asset/commands/171.png",
    "/opt/luadraws/appscommon/asset/commands/172.png",
    "/opt/luadraws/appscommon/asset/commands/173.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/1861D98D-B831-4DD7-96DD-58FD0EA1B045.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/1861D98D-B831-4DD7-96DD-58FD0EA1B045_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/1861D98D-B831-4DD7-96DD-58FD0EA1B045_smallon.png",
    "/opt/luadraws/appscommon/asset/commands/193.png",
    "/opt/luadraws/appscommon/asset/commands/195.png",
    "/opt/luadraws/appscommon/asset/commands/196.png",
    "/opt/luadraws/appscommon/asset/commands/197.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/1978F30F-E27F-4126-B622-FC230936AE2F.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/1978F30F-E27F-4126-B622-FC230936AE2F_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/1978F30F-E27F-4126-B622-FC230936AE2F_smallon.png",
    "/opt/luadraws/appscommon/asset/commands/2.png",
    "/opt/luadraws/appscommon/asset/commands/200.png",
    "/opt/luadraws/appscommon/asset/commands/201.png",
    "/opt/luadraws/appscommon/asset/commands/203.png",
    "/opt/luadraws/appscommon/asset/commands/204.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/204F0071-4B64-4577-BDA9-E726D6480ABF.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/204F0071-4B64-4577-BDA9-E726D6480ABF_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/204F0071-4B64-4577-BDA9-E726D6480ABF_smallon.png",
    "/opt/luadraws/appscommon/asset/commands/207.png",
    "/opt/luadraws/appscommon/asset/commands/209.png",
    "/opt/luadraws/appscommon/test/favorites/210.png",
    "/opt/luadraws/appscommon/asset/commands/212.png",
    "/opt/luadraws/appscommon/asset/commands/215.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/21AA7D88-E238-49B3-9933-276232B7DC6C.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/21AA7D88-E238-49B3-9933-276232B7DC6C_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/21AA7D88-E238-49B3-9933-276232B7DC6C_smallon.png",
    "/opt/luadraws/appscommon/asset/commands/223.png",
    "/opt/luadraws/appscommon/asset/commands/225.png",
    "/opt/luadraws/appscommon/asset/commands/226.png",
    "/opt/luadraws/appscommon/asset/commands/227.png",
    "/opt/luadraws/appscommon/test/favorites/228.png",
    "/opt/luadraws/appscommon/test/favorites/229.png",
    "/opt/luadraws/appscommon/test/favorites/230.png",
    "/opt/luadraws/appscommon/test/favorites/231.png",
    "/opt/luadraws/appscommon/test/favorites/234.png",
    "/opt/luadraws/appscommon/test/favorites/237.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/257C953F-B575-4F4D-8429-F8EAA1DE8241.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/257C953F-B575-4F4D-8429-F8EAA1DE8241_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/257C953F-B575-4F4D-8429-F8EAA1DE8241_on.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/257C953F-B575-4F4D-8429-F8EAA1DE8241_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/257C953F-B575-4F4D-8429-F8EAA1DE8241_smallon.png",
    "/opt/luadraws/appscommon/asset/commands/259.png",
    "/opt/luadraws/appscommon/asset/commands/260.png",
    "/opt/luadraws/appscommon/asset/commands/261.png",
    "/opt/luadraws/appscommon/asset/commands/262.png",
    "/opt/luadraws/appscommon/asset/commands/267.png",
    "/opt/luadraws/appscommon/asset/commands/268.png",
    "/opt/luadraws/appscommon/asset/commands/269.png",
    "/opt/luadraws/appscommon/content/27-Dresses.png",
    "/opt/luadraws/appscommon/asset/commands/270.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/27BBF517-B5EA-46CE-8155-08F6D48E0BCE.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/27BBF517-B5EA-46CE-8155-08F6D48E0BCE_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/27BBF517-B5EA-46CE-8155-08F6D48E0BCE_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/29281B8D-FC8D-4C13-89C4-60705B8429F9.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/29281B8D-FC8D-4C13-89C4-60705B8429F9_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/29281B8D-FC8D-4C13-89C4-60705B8429F9_smallon.png",
    "/opt/luadraws/appscommon/asset/gesture/commands/3.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/31179E2F-BD17-48E9-95C0-22CEB36C6188.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/31179E2F-BD17-48E9-95C0-22CEB36C6188_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/31179E2F-BD17-48E9-95C0-22CEB36C6188_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/311D40B5-6CF9-4DA2-8820-E17012B852A1.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/311D40B5-6CF9-4DA2-8820-E17012B852A1_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/311D40B5-6CF9-4DA2-8820-E17012B852A1_smallon.png",
    "/opt/luadraws/appscommon/asset/commands/32.png",
    "/opt/luadraws/appscommon/asset/commands/33.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/349826B4-FA41-4AF4-B032-D5280B1363AC.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/349826B4-FA41-4AF4-B032-D5280B1363AC_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/349826B4-FA41-4AF4-B032-D5280B1363AC_on.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/349826B4-FA41-4AF4-B032-D5280B1363AC_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/349826B4-FA41-4AF4-B032-D5280B1363AC_smallon.png",
    "/opt/luadraws/appscommon/asset/commands/36.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/363CE48C-B589-48FA-99D9-6AE5056C1E9C.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/363CE48C-B589-48FA-99D9-6AE5056C1E9C_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/363CE48C-B589-48FA-99D9-6AE5056C1E9C_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/36D512D1-9F0B-4084-89A1-63B6947E9587.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/36D512D1-9F0B-4084-89A1-63B6947E9587_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/36D512D1-9F0B-4084-89A1-63B6947E9587_smallon.png",
    "/opt/luadraws/appscommon/asset/commands/37.png",
    "/opt/luadraws/appscommon/asset/commands/38.png",
    "/opt/luadraws/appscommon/asset/commands/39.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/3AEBFA09-DE9A-46F5-86FB-AC5E585295FB.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/3AEBFA09-DE9A-46F5-86FB-AC5E585295FB_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/3AEBFA09-DE9A-46F5-86FB-AC5E585295FB_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/3BF99E7B-9904-4AFA-8D3D-7337CD8E9BFD.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/3BF99E7B-9904-4AFA-8D3D-7337CD8E9BFD_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/3BF99E7B-9904-4AFA-8D3D-7337CD8E9BFD_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/3D057F31-87AD-4AD5-BCFD-453403A21D29.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/3D057F31-87AD-4AD5-BCFD-453403A21D29_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/3D057F31-87AD-4AD5-BCFD-453403A21D29_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/3D423017-BA9E-4132-A885-69222CFE4842.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/3D423017-BA9E-4132-A885-69222CFE4842_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/3D423017-BA9E-4132-A885-69222CFE4842_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/3FB5EEAD-419D-472F-8232-3BBBED1F4874.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/3FB5EEAD-419D-472F-8232-3BBBED1F4874_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/3FB5EEAD-419D-472F-8232-3BBBED1F4874_smallon.png",
    "/opt/luadraws/appscommon/asset/commands/4.png",
    "/opt/luadraws/appscommon/asset/commands/40.png",
    "/opt/luadraws/appscommon/asset/commands/41.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/41BF3AA6-DA1D-4115-A225-E99F475D7DC7.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/41BF3AA6-DA1D-4115-A225-E99F475D7DC7_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/41BF3AA6-DA1D-4115-A225-E99F475D7DC7_smallon.png",
    "/opt/luadraws/appscommon/asset/commands/42.png",
    "/opt/luadraws/appscommon/asset/commands/43.png",
    "/opt/luadraws/appscommon/asset/commands/44.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/46700828-34B6-42B9-9D6A-968BC681172A.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/46700828-34B6-42B9-9D6A-968BC681172A_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/46700828-34B6-42B9-9D6A-968BC681172A_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/468668AB-2587-4662-9E89-CF66BD70F314.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/468668AB-2587-4662-9E89-CF66BD70F314_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/468668AB-2587-4662-9E89-CF66BD70F314_smallon.png",
    "/opt/luadraws/appscommon/asset/commands/49.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/4A703D51-717D-4BD3-8457-3442879A7DCC.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/4A703D51-717D-4BD3-8457-3442879A7DCC_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/4A703D51-717D-4BD3-8457-3442879A7DCC_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/4AE30392-221F-4718-9E17-ACE55F27CD3D.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/4AE30392-221F-4718-9E17-ACE55F27CD3D_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/4AE30392-221F-4718-9E17-ACE55F27CD3D_on.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/4AE30392-221F-4718-9E17-ACE55F27CD3D_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/4AE30392-221F-4718-9E17-ACE55F27CD3D_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/4D002443-A954-47C3-98C5-F24E53B1E628.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/4D002443-A954-47C3-98C5-F24E53B1E628_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/4D002443-A954-47C3-98C5-F24E53B1E628_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperDevice/5.png",
    "/opt/luadraws/appscommon/test/favorites/50.png",
    "/opt/luadraws/appscommon/test/favorites/500.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/50EA2DE1-D490-4C34-BDA9-F93B5B4342FC.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/50EA2DE1-D490-4C34-BDA9-F93B5B4342FC_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/50EA2DE1-D490-4C34-BDA9-F93B5B4342FC_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/5180221E-8F0C-459E-A61C-6D6E02BB2A0C.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/5180221E-8F0C-459E-A61C-6D6E02BB2A0C_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/5180221E-8F0C-459E-A61C-6D6E02BB2A0C_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/5248477C-D901-49E0-A8A6-24F212443817.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/5248477C-D901-49E0-A8A6-24F212443817_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/5248477C-D901-49E0-A8A6-24F212443817_smallon.png",
    "/opt/luadraws/appscommon/asset/commands/53.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/53469038-7E1C-4241-B9BD-BAE95CC0509C.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/53469038-7E1C-4241-B9BD-BAE95CC0509C_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/53469038-7E1C-4241-B9BD-BAE95CC0509C_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/56887e6f-3c8c-4fb5-b25f-ca027e8cbc3c_small.png",
    "/opt/luadraws/appscommon/asset/commands/57.png",
    "/opt/luadraws/appscommon/asset/commands/58.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/58DF2164-056E-4965-A911-CAE9621E0885.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/58DF2164-056E-4965-A911-CAE9621E0885_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/58DF2164-056E-4965-A911-CAE9621E0885_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/5BBC2BC3-551A-493B-B374-3EC77EB5B1EB.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/5BBC2BC3-551A-493B-B374-3EC77EB5B1EB_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/5BBC2BC3-551A-493B-B374-3EC77EB5B1EB_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/5BE0F80A-D144-40B0-A467-B67A7633282A.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/5BE0F80A-D144-40B0-A467-B67A7633282A_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/5BE0F80A-D144-40B0-A467-B67A7633282A_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/5F5E0C9D-1D5A-4F6F-9DD4-243AFCCD8285.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/5F5E0C9D-1D5A-4F6F-9DD4-243AFCCD8285_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/5F5E0C9D-1D5A-4F6F-9DD4-243AFCCD8285_smallon.png",
    "/opt/luadraws/appscommon/asset/commands/6.png",
    "/opt/luadraws/appscommon/test/favorites/602.png",
    "/opt/luadraws/appscommon/asset/commands/62.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/6231922F-AB2E-4AE1-A111-41B09B6F3E08.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/6231922F-AB2E-4AE1-A111-41B09B6F3E08_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/6231922F-AB2E-4AE1-A111-41B09B6F3E08_on.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/6231922F-AB2E-4AE1-A111-41B09B6F3E08_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/6231922F-AB2E-4AE1-A111-41B09B6F3E08_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperDevice/63.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/63677E44-C3AC-46CB-873D-E948BB64A727.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/63677E44-C3AC-46CB-873D-E948BB64A727_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/63677E44-C3AC-46CB-873D-E948BB64A727_smallon.png",
    "/opt/luadraws/appscommon/asset/commands/64.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/64657363-41A2-4EBD-A5FD-BA7CF83DE4D3.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/64657363-41A2-4EBD-A5FD-BA7CF83DE4D3_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/64657363-41A2-4EBD-A5FD-BA7CF83DE4D3_smallon.png",
    "/opt/luadraws/appscommon/asset/commands/65.png",
    "/opt/luadraws/appscommon/asset/commands/66.png",
    "/opt/luadraws/appscommon/asset/commands/67.png",
    "/opt/luadraws/appscommon/asset/commands/68.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/68AA6991-A06F-49FA-9BE6-FE882E03D979.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/68AA6991-A06F-49FA-9BE6-FE882E03D979_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/68AA6991-A06F-49FA-9BE6-FE882E03D979_on.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/68AA6991-A06F-49FA-9BE6-FE882E03D979_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/68AA6991-A06F-49FA-9BE6-FE882E03D979_smallon.png",
    "/opt/luadraws/appscommon/asset/commands/69.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/6D621A24-72D6-4CCD-8ED8-1114B52952AE.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/6D621A24-72D6-4CCD-8ED8-1114B52952AE_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/6D621A24-72D6-4CCD-8ED8-1114B52952AE_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/6E24F18E-EA94-4A87-A4AE-1F2FAF1A1099.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/6E24F18E-EA94-4A87-A4AE-1F2FAF1A1099_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/6E24F18E-EA94-4A87-A4AE-1F2FAF1A1099_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/6EBD03B8-C815-48BE-ADBB-D36E06CAAC5E.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/6EBD03B8-C815-48BE-ADBB-D36E06CAAC5E_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/6EBD03B8-C815-48BE-ADBB-D36E06CAAC5E_smallon.png",
    "/opt/luadraws/appscommon/asset/commands/7.png",
    "/opt/luadraws/appscommon/asset/commands/70.png",
    "/opt/luadraws/appscommon/asset/commands/71.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/718B691B-DF39-4787-989D-EAB9D39D595E.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/718B691B-DF39-4787-989D-EAB9D39D595E_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/718B691B-DF39-4787-989D-EAB9D39D595E_smallon.png",
    "/opt/luadraws/appscommon/asset/commands/72.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/72D0AAB4-2ED8-4644-84D2-0031BDAE356E.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/72D0AAB4-2ED8-4644-84D2-0031BDAE356E_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/72D0AAB4-2ED8-4644-84D2-0031BDAE356E_smallon.png",
    "/opt/luadraws/appscommon/asset/commands/74.png",
    "/opt/luadraws/appscommon/asset/commands/75.png",
    "/opt/luadraws/appscommon/asset/commands/76.png",
    "/opt/luadraws/appscommon/asset/commands/77.png",
    "/opt/luadraws/appscommon/test/favorites/78.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/7A38712D-0BB0-4D3C-B9AF-D54FF86CC9CC.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/7A38712D-0BB0-4D3C-B9AF-D54FF86CC9CC_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/7A38712D-0BB0-4D3C-B9AF-D54FF86CC9CC_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/7B7FF0C6-CC71-498D-8B1E-C029CBB07CF3.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/7B7FF0C6-CC71-498D-8B1E-C029CBB07CF3_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/7B7FF0C6-CC71-498D-8B1E-C029CBB07CF3_smallon.png",
    "/opt/luadraws/appscommon/asset/commands/8.png",
    "/opt/luadraws/appscommon/asset/commands/80.png",
    "/opt/luadraws/appscommon/test/favorites/800.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/818AD711-EAC5-42E8-80DC-D5ED9F1046F4.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/818AD711-EAC5-42E8-80DC-D5ED9F1046F4_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/818AD711-EAC5-42E8-80DC-D5ED9F1046F4_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/818D06A7-7821-4380-8A62-719A9D6B9C9B.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/818D06A7-7821-4380-8A62-719A9D6B9C9B_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/818D06A7-7821-4380-8A62-719A9D6B9C9B_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/819ABAB3-94AD-4798-8B71-BD98C829EB89.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/819ABAB3-94AD-4798-8B71-BD98C829EB89_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/819ABAB3-94AD-4798-8B71-BD98C829EB89_smallon.png",
    "/opt/luadraws/appscommon/asset/commands/83.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/835B9806-A8F5-4395-9AE7-A1086D75F5D3.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/835B9806-A8F5-4395-9AE7-A1086D75F5D3_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/835B9806-A8F5-4395-9AE7-A1086D75F5D3_smallon.png",
    "/opt/luadraws/appscommon/test/favorites/84.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/840AD7C6-5295-465F-A6AE-9BC9154B6549.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/840AD7C6-5295-465F-A6AE-9BC9154B6549_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/840AD7C6-5295-465F-A6AE-9BC9154B6549_on.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/840AD7C6-5295-465F-A6AE-9BC9154B6549_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/840AD7C6-5295-465F-A6AE-9BC9154B6549_smallon.png",
    "/opt/luadraws/appscommon/asset/commands/85.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/86D46E83-04EA-460A-B3DC-70A0246C7794.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/86D46E83-04EA-460A-B3DC-70A0246C7794_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/86D46E83-04EA-460A-B3DC-70A0246C7794_smallon.png",
    "/opt/luadraws/appscommon/asset/commands/88.png",
    "/opt/luadraws/appscommon/asset/commands/89.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/897101B2-567B-11E7-907B-A6006AD3DBA0.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/897101B2-567B-11E7-907B-A6006AD3DBA0_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/897101B2-567B-11E7-907B-A6006AD3DBA0_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/8A4CC6CD-16E8-40E4-8C91-2917076F967D.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/8A4CC6CD-16E8-40E4-8C91-2917076F967D_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/8A4CC6CD-16E8-40E4-8C91-2917076F967D_on.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/8A4CC6CD-16E8-40E4-8C91-2917076F967D_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/8A4CC6CD-16E8-40E4-8C91-2917076F967D_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/8B271ADA-D2ED-477B-BFF2-D2450245C3B0.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/8B271ADA-D2ED-477B-BFF2-D2450245C3B0_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/8B271ADA-D2ED-477B-BFF2-D2450245C3B0_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/8C07FD25-A715-4A64-A4F9-46B0B7A0C1EF.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/8C07FD25-A715-4A64-A4F9-46B0B7A0C1EF_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/8C07FD25-A715-4A64-A4F9-46B0B7A0C1EF_smallon.png",
    "/opt/luadraws/appscommon/asset/background/8d8f352a-131e-11e2-8581-b78bf89f9455.png",
    "/opt/luadraws/appscommon/asset/background/8d8f352a-131e-11e2-8581-b78bf89f9455_small.png",
    "/opt/luadraws/appscommon/asset/commands/9.png",
    "/opt/luadraws/appscommon/asset/commands/90.png",
    "/opt/luadraws/appscommon/test/favorites/900.png",
    "/opt/luadraws/appscommon/asset/commands/91.png",
    "/opt/luadraws/appscommon/asset/commands/92.png",
    "/opt/luadraws/appscommon/asset/commands/93.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/93CE3ABA-5FED-4374-ADC1-D5CD36DEDB36.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/93CE3ABA-5FED-4374-ADC1-D5CD36DEDB36_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/93CE3ABA-5FED-4374-ADC1-D5CD36DEDB36_smallon.png",
    "/opt/luadraws/appscommon/asset/commands/94.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/9532487A-4FBF-4BEF-ADD3-3CDE6EE8DB16.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/9532487A-4FBF-4BEF-ADD3-3CDE6EE8DB16_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/9532487A-4FBF-4BEF-ADD3-3CDE6EE8DB16_on.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/9532487A-4FBF-4BEF-ADD3-3CDE6EE8DB16_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/9532487A-4FBF-4BEF-ADD3-3CDE6EE8DB16_smallon.png",
    "/opt/luadraws/appscommon/asset/commands/96.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/970C1E6E-9E37-48F1-BAF0-EABDDB9E989B.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/970C1E6E-9E37-48F1-BAF0-EABDDB9E989B_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/970C1E6E-9E37-48F1-BAF0-EABDDB9E989B_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/974D2E15-D103-463A-8386-36B9EBD4037F.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/974D2E15-D103-463A-8386-36B9EBD4037F_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/974D2E15-D103-463A-8386-36B9EBD4037F_smallon.png",
    "/opt/luadraws/appscommon/asset/background/9927055c-131e-11e2-b78a-63d07f7b7808.png",
    "/opt/luadraws/appscommon/asset/background/9927055c-131e-11e2-b78a-63d07f7b7808_small.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/9B0478B4-CB51-4CC8-B58E-682033DFC8EF.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/9B0478B4-CB51-4CC8-B58E-682033DFC8EF_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/9B0478B4-CB51-4CC8-B58E-682033DFC8EF_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/9C0B36C2-F503-41FA-B957-4A0BCC7E4D8F.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/9C0B36C2-F503-41FA-B957-4A0BCC7E4D8F_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/9C0B36C2-F503-41FA-B957-4A0BCC7E4D8F_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/9CCF9A96-B984-4AEB-9227-9B565FF74E06.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/9CCF9A96-B984-4AEB-9227-9B565FF74E06_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/9CCF9A96-B984-4AEB-9227-9B565FF74E06_on.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/9CCF9A96-B984-4AEB-9227-9B565FF74E06_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/9CCF9A96-B984-4AEB-9227-9B565FF74E06_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/9CEC604E-B876-4953-88D2-7CD6283D3275.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/9CEC604E-B876-4953-88D2-7CD6283D3275_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/9CEC604E-B876-4953-88D2-7CD6283D3275_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/9D24EB35-468B-4148-A6A2-BB764AA9609C.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/9D24EB35-468B-4148-A6A2-BB764AA9609C_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/9D24EB35-468B-4148-A6A2-BB764AA9609C_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/9D3EA5D0-9E27-4488-922E-F706C7FA1A8C.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/9D3EA5D0-9E27-4488-922E-F706C7FA1A8C_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/9D3EA5D0-9E27-4488-922E-F706C7FA1A8C_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/9D6B957C-8A14-4C92-ADEE-DD0C8FBB2366.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/9D6B957C-8A14-4C92-ADEE-DD0C8FBB2366_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/9D6B957C-8A14-4C92-ADEE-DD0C8FBB2366_on.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/9D6B957C-8A14-4C92-ADEE-DD0C8FBB2366_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/9D6B957C-8A14-4C92-ADEE-DD0C8FBB2366_smallon.png",
    "/opt/luadraws/appscommon/asset/background/9f67b146-131e-11e2-9510-7f6da0f7f23b.png",
    "/opt/luadraws/appscommon/asset/background/9f67b146-131e-11e2-9510-7f6da0f7f23b_small.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/A1164C5F-1D7A-4B7F-BBEC-E9F5ACF303B7.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/A1164C5F-1D7A-4B7F-BBEC-E9F5ACF303B7_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/A1164C5F-1D7A-4B7F-BBEC-E9F5ACF303B7_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/A12FF2BE-5C15-4E5D-8E51-1F328716EF3D.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/A12FF2BE-5C15-4E5D-8E51-1F328716EF3D_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/A12FF2BE-5C15-4E5D-8E51-1F328716EF3D_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/A181D535-D966-4178-91F9-57278BE8D7EA.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/A181D535-D966-4178-91F9-57278BE8D7EA_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/A181D535-D966-4178-91F9-57278BE8D7EA_on.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/A181D535-D966-4178-91F9-57278BE8D7EA_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/A181D535-D966-4178-91F9-57278BE8D7EA_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/A3A7FE08-E4DD-4B05-B0A9-945CD717A09B.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/A3A7FE08-E4DD-4B05-B0A9-945CD717A09B_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/A3A7FE08-E4DD-4B05-B0A9-945CD717A09B_on.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/A3A7FE08-E4DD-4B05-B0A9-945CD717A09B_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/A3A7FE08-E4DD-4B05-B0A9-945CD717A09B_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/A54AB6F8-8FBE-4A90-A43E-2C9993961EFD.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/A54AB6F8-8FBE-4A90-A43E-2C9993961EFD_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/A54AB6F8-8FBE-4A90-A43E-2C9993961EFD_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/A648AC27-8B04-4CAD-A2B2-82A83BCDB741.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/A648AC27-8B04-4CAD-A2B2-82A83BCDB741_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/A648AC27-8B04-4CAD-A2B2-82A83BCDB741_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/AB95C212-7B27-4118-8CD3-0E595EA061D5.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/AB95C212-7B27-4118-8CD3-0E595EA061D5_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/AB95C212-7B27-4118-8CD3-0E595EA061D5_smallon.png",
    "/opt/luadraws/appscommon/asset/background/ab969216-131e-11e2-abe8-9710f8cc7eb0.png",
    "/opt/luadraws/appscommon/asset/background/ab969216-131e-11e2-abe8-9710f8cc7eb0_small.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/AC921110-8F9C-40A3-B51C-06F3B1E18C92.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/AC921110-8F9C-40A3-B51C-06F3B1E18C92_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/AC921110-8F9C-40A3-B51C-06F3B1E18C92_on.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/AC921110-8F9C-40A3-B51C-06F3B1E18C92_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/AC921110-8F9C-40A3-B51C-06F3B1E18C92_smallon.png",
    "/opt/luadraws/appscommon/tde/testhopsbutton/activity.png",
    "/opt/luadraws/appscommon/asset/tutorial/activityCoach.png",
    "/opt/luadraws/appscommon/asset/footer/activitygreyline.png",
    "/opt/luadraws/appscommon/asset/footer/add.png",
    "/opt/luadraws/appscommon/asset/gesture/add_circle.png",
    "/opt/luadraws/appscommon/asset/gesture/add_s.png",
    "/opt/luadraws/appscommon/asset/gesture/add_swipe.png",
    "/opt/luadraws/appscommon/asset/addphoto_small.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/album1.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/alert.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/alert_big.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/alert_small.png",
    "/opt/luadraws/appscommon/asset/pairing/all.png",
    "/opt/luadraws/appscommon/asset/notification/allert_small.png",
    "/opt/luadraws/appscommon/content/Andrew-Marr1.png",
    "/opt/luadraws/appscommon/asset/edit/arrow.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/arrow_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/arrow_on.png",
    "/opt/luadraws/appscommon/asset/footer/arrowdown.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/B25A8282-30CE-4EA3-9F92-3E25474B076B.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/B25A8282-30CE-4EA3-9F92-3E25474B076B_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/B25A8282-30CE-4EA3-9F92-3E25474B076B_smallon.png",
    "/opt/luadraws/appscommon/asset/background/b2bda41c-131e-11e2-9a42-b76c2c03ce1b.png",
    "/opt/luadraws/appscommon/asset/background/b2bda41c-131e-11e2-9a42-b76c2c03ce1b_small.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/B4241984-3855-46C7-A940-3604743297BD.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/B4241984-3855-46C7-A940-3604743297BD_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/B4241984-3855-46C7-A940-3604743297BD_on.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/B4241984-3855-46C7-A940-3604743297BD_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/B4241984-3855-46C7-A940-3604743297BD_smallon.png",
    "/opt/luadraws/appscommon/asset/background/b8bb2074-131e-11e2-ae9f-b3f5f4c18767.png",
    "/opt/luadraws/appscommon/asset/background/b8bb2074-131e-11e2-ae9f-b3f5f4c18767_small.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/BAB09C4A-E61D-4284-B1F3-84135F562217.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/BAB09C4A-E61D-4284-B1F3-84135F562217_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/BAB09C4A-E61D-4284-B1F3-84135F562217_smallon.png",
    "/opt/luadraws/appscommon/asset/footer/back.png",
    "/opt/luadraws/appscommon/content/back_btn.png",
    "/opt/luadraws/appscommon/asset/gesture/background.png",
    "/opt/luadraws/appscommon/asset/edit/backspace.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/BF4C747E-C437-423E-9801-535E0EA55848.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/BF4C747E-C437-423E-9801-535E0EA55848_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/BF4C747E-C437-423E-9801-535E0EA55848_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/bg_check_box.png",
    "/opt/luadraws/appscommon/asset/background/bg_selected_box.png",
    "/opt/luadraws/examples/asset/bkimage.png",
    "/opt/luadraws/appscommon/asset/hopsHomeAutomation/black_line.png",
    "/opt/luadraws/appscommon/asset/pairing/blastera.png",
    "/opt/luadraws/appscommon/asset/pairing/blasterb.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/blinds_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/blinds_on.png",
    "/opt/luadraws/appscommon/asset/notification/bluetooth.png",
    "/opt/luadraws/appscommon/asset/hub/bluetooth_s.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/bri.png",
    "/opt/luadraws/appscommon/asset/hue/brightness.png",
    "/opt/luadraws/appscommon/content/britainsgottalent.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/bulb.png",
    "/opt/luadraws/appscommon/asset/hue/bulb_big.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/bulb_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/bulb_on.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/bulb_small.png",
    "/opt/luadraws/appscommon/asset/buttonBg.png",
    "/opt/luadraws/appscommon/asset/numpad/c.png",
    "/opt/luadraws/appscommon/asset/background/c27fb7a6-131d-11e2-8085-bb50198c538b.png",
    "/opt/luadraws/appscommon/asset/background/c27fb7a6-131d-11e2-8085-bb50198c538b_small.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/C45B3641-9CE3-43D8-907F-F87838A86C84.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/C45B3641-9CE3-43D8-907F-F87838A86C84_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/C45B3641-9CE3-43D8-907F-F87838A86C84_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/C4D124B8-F851-4200-86C0-B38494FE6167.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/C4D124B8-F851-4200-86C0-B38494FE6167_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/C4D124B8-F851-4200-86C0-B38494FE6167_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/C62C7998-D6BF-4C2D-9E6C-47440E28A113.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/C62C7998-D6BF-4C2D-9E6C-47440E28A113_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/C62C7998-D6BF-4C2D-9E6C-47440E28A113_smallon.png",
    "/opt/luadraws/appscommon/asset/background/c6848614-131e-11e2-8672-dbd27517bd91.png",
    "/opt/luadraws/appscommon/asset/background/c6848614-131e-11e2-8672-dbd27517bd91_small.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/C83A52E3-5615-4A0B-987E-58C3D85FFCCD.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/C83A52E3-5615-4A0B-987E-58C3D85FFCCD_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/C83A52E3-5615-4A0B-987E-58C3D85FFCCD_on.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/C83A52E3-5615-4A0B-987E-58C3D85FFCCD_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/C83A52E3-5615-4A0B-987E-58C3D85FFCCD_smallon.png",
    "/opt/luadraws/appscommon/content/caprica.png",
    "/opt/luadraws/appscommon/content/case_histories.png",
    "/opt/luadraws/appscommon/asset/notification/caution.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/CB589261-82DB-4113-BC1B-C09EC6E17B2C.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/CB589261-82DB-4113-BC1B-C09EC6E17B2C_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/CB589261-82DB-4113-BC1B-C09EC6E17B2C_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/cd.png",
    "/opt/luadraws/appscommon/asset/background/cd4e7be4-131e-11e2-888a-df753ee9c6df.png",
    "/opt/luadraws/appscommon/asset/background/cd4e7be4-131e-11e2-888a-df753ee9c6df_small.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/CD78E011-E7FD-42EA-B6D8-FAFCA64B9C09.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/CD78E011-E7FD-42EA-B6D8-FAFCA64B9C09_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/CD78E011-E7FD-42EA-B6D8-FAFCA64B9C09_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/CEDA3F57-1D34-48F0-852D-EC9C425B2733.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/CEDA3F57-1D34-48F0-852D-EC9C425B2733_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/CEDA3F57-1D34-48F0-852D-EC9C425B2733_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/CEDD3F0F-932A-4135-8F2D-1670550F20EE.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/CEDD3F0F-932A-4135-8F2D-1670550F20EE_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/CEDD3F0F-932A-4135-8F2D-1670550F20EE_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/CFA819F4-DB13-4F04-985D-D59087108D62.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/CFA819F4-DB13-4F04-985D-D59087108D62_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/CFA819F4-DB13-4F04-985D-D59087108D62_smallon.png",
    "/opt/luadraws/appscommon/asset/notification/charged.png",
    "/opt/luadraws/appscommon/asset/header/charging.png",
    "/opt/luadraws/appscommon/asset/fwUpdate/chargingCradle.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/checkbox.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/checkbox_true.png",
    "/opt/luadraws/appscommon/asset/settings/checkmark.png",
    "/opt/luadraws/appscommon/asset/home/chevron.png",
    "/opt/luadraws/appscommon/asset/home/chevron_white.png",
    "/opt/luadraws/appscommon/asset/clock_big.png",
    "/opt/luadraws/appscommon/asset/clock_green.png",
    "/opt/luadraws/appscommon/asset/clock_small.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/close.png",
    "/opt/luadraws/appscommon/asset/footer/collapse.png",
    "/opt/luadraws/appscommon/asset/hue/color.png",
    "/opt/luadraws/appscommon/asset/commands/color1.png",
    "/opt/luadraws/appscommon/asset/commands/color2.png",
    "/opt/luadraws/appscommon/asset/commands/color3.png",
    "/opt/luadraws/appscommon/asset/commands/color4.png",
    "/opt/luadraws/appscommon/asset/commands/color5.png",
    "/opt/luadraws/appscommon/asset/settings/commands_preview.png",
    "/opt/luadraws/appscommon/asset/notification/computer.png",
    "/opt/luadraws/appscommon/asset/hue/connectHub.png",
    "/opt/luadraws/appscommon/asset/pairing/connecting_fireTV.png",
    "/opt/luadraws/appscommon/asset/pairing/connecting_nexusplayer.png",
    "/opt/luadraws/appscommon/asset/pairing/connecting_ps3.png",
    "/opt/luadraws/appscommon/asset/pairing/connecting_ps4.png",
    "/opt/luadraws/appscommon/asset/pairing/connecting_Wii.png",
    "/opt/luadraws/appscommon/asset/pairing/connecting_WiiU.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/covering_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/covering_on.png",
    "/opt/luadraws/appscommon/tde/testbattery/cradle.png",
    "/opt/luadraws/appscommon/asset/fwUpdate/cradleDownload.png",
    "/opt/luadraws/appscommon/asset/fwUpdate/cradleSetup.png",
    "/opt/luadraws/appscommon/content/cricket_the_ashes.png",
    "/opt/luadraws/appscommon/asset/edit/cross.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/ct.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/D1D5E928-D0AD-488A-A43E-56FD6D17209B.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/D1D5E928-D0AD-488A-A43E-56FD6D17209B_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/D1D5E928-D0AD-488A-A43E-56FD6D17209B_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/D22A587C-E45C-4B4A-9396-19396EB8E32B.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/D22A587C-E45C-4B4A-9396-19396EB8E32B_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/D22A587C-E45C-4B4A-9396-19396EB8E32B_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/D4F91D44-F634-41FB-A9BE-FC8F63ABCED2.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/D4F91D44-F634-41FB-A9BE-FC8F63ABCED2_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/D4F91D44-F634-41FB-A9BE-FC8F63ABCED2_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/D636FD4E-016C-447F-BA4A-25E8943E23F4.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/D636FD4E-016C-447F-BA4A-25E8943E23F4_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/D636FD4E-016C-447F-BA4A-25E8943E23F4_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/D70209CE-A536-4194-84D5-1648087BB060.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/D70209CE-A536-4194-84D5-1648087BB060_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/D70209CE-A536-4194-84D5-1648087BB060_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/D7F21109-8F71-4EDB-990A-BCAB435EFB92.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/D7F21109-8F71-4EDB-990A-BCAB435EFB92_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/D7F21109-8F71-4EDB-990A-BCAB435EFB92_on.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/D7F21109-8F71-4EDB-990A-BCAB435EFB92_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/D7F21109-8F71-4EDB-990A-BCAB435EFB92_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/DEC07396-B858-47E8-AE50-4AB346AF1D98.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/DEC07396-B858-47E8-AE50-4AB346AF1D98_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/DEC07396-B858-47E8-AE50-4AB346AF1D98_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperDevice/default.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/device_bg.png",
    "/opt/luadraws/appscommon/asset/hub/device_blaster.png",
    "/opt/luadraws/appscommon/asset/hub/device_group2.png",
    "/opt/luadraws/appscommon/asset/hub/device_group3.png",
    "/opt/luadraws/appscommon/asset/hub/device_group4.png",
    "/opt/luadraws/appscommon/asset/tutorial/deviceCoach.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/devicelock_lock.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/devicelock_unlock.png",
    "/opt/luadraws/appscommon/asset/footer/devices.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/DFF3A4B7-B2A5-41F6-8347-77CAC20A7DD0.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/DFF3A4B7-B2A5-41F6-8347-77CAC20A7DD0_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/DFF3A4B7-B2A5-41F6-8347-77CAC20A7DD0_smallon.png",
    "/opt/luadraws/appscommon/asset/notification/div_line.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/divline.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/divline_02.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/doorlock_lock.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/doorlock_unlock.png",
    "/opt/luadraws/appscommon/asset/footer/downarrow.png",
    "/opt/luadraws/appscommon/asset/fwUpdate/download_icon.png",
    "/opt/luadraws/appscommon/content/drwho.png",
    "/opt/luadraws/appscommon/asset/notification/dvd.png",
    "/opt/luadraws/appscommon/asset/numpad/e.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/E816D949-6F22-4FA2-A278-17FABE2CFCC9.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/E816D949-6F22-4FA2-A278-17FABE2CFCC9_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/E816D949-6F22-4FA2-A278-17FABE2CFCC9_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/E942EDFA-826D-4B06-9E8F-073F8895E69C.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/E942EDFA-826D-4B06-9E8F-073F8895E69C_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/E942EDFA-826D-4B06-9E8F-073F8895E69C_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/EAC61C29-ABB4-4545-9F69-85010B4CCAD5.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/EAC61C29-ABB4-4545-9F69-85010B4CCAD5_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/EAC61C29-ABB4-4545-9F69-85010B4CCAD5_on.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/EAC61C29-ABB4-4545-9F69-85010B4CCAD5_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/EAC61C29-ABB4-4545-9F69-85010B4CCAD5_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/EB6113E5-431D-4642-9348-F1FD23207B69.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/EB6113E5-431D-4642-9348-F1FD23207B69_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/EB6113E5-431D-4642-9348-F1FD23207B69_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/EC6648B8-49EE-4457-95E4-F31B242D989A.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/EC6648B8-49EE-4457-95E4-F31B242D989A_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/EC6648B8-49EE-4457-95E4-F31B242D989A_on.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/EC6648B8-49EE-4457-95E4-F31B242D989A_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/EC6648B8-49EE-4457-95E4-F31B242D989A_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/EDCD349E-0BB5-4320-A1AE-D409BCFBA325.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/EDCD349E-0BB5-4320-A1AE-D409BCFBA325_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/EDCD349E-0BB5-4320-A1AE-D409BCFBA325_smallon.png",
    "/opt/luadraws/appscommon/asset/footer/edit.png",
    "/opt/luadraws/appscommon/asset/footer/edit_lock.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/EFD06B84-DCE8-4BF7-AF0C-AFAC990862B5.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/EFD06B84-DCE8-4BF7-AF0C-AFAC990862B5_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/EFD06B84-DCE8-4BF7-AF0C-AFAC990862B5_smallon.png",
    "/opt/luadraws/appscommon/asset/footer/expand.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/F30D50E9-96A2-4A44-92D5-9A42431F83DA.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/F30D50E9-96A2-4A44-92D5-9A42431F83DA_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/F30D50E9-96A2-4A44-92D5-9A42431F83DA_on.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/F30D50E9-96A2-4A44-92D5-9A42431F83DA_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/F30D50E9-96A2-4A44-92D5-9A42431F83DA_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/FA224AD1-A6B0-4FB3-84A1-9EE204C0DCD9.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/FA224AD1-A6B0-4FB3-84A1-9EE204C0DCD9_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/FA224AD1-A6B0-4FB3-84A1-9EE204C0DCD9_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/FAD05710-2621-4042-9DD4-B3466665A584.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/FAD05710-2621-4042-9DD4-B3466665A584_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/FAD05710-2621-4042-9DD4-B3466665A584_on.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/FAD05710-2621-4042-9DD4-B3466665A584_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/FAD05710-2621-4042-9DD4-B3466665A584_smallon.png",
    "/opt/luadraws/appscommon/asset/favlineh.png",
    "/opt/luadraws/appscommon/asset/favlinetop.png",
    "/opt/luadraws/appscommon/asset/favlinev.png",
    "/opt/luadraws/appscommon/asset/settings/favorites_preview.png",
    "/opt/luadraws/appscommon/asset/favremove.png",
    "/opt/luadraws/appscommon/asset/favrokuline.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/FCF344CE-4029-406C-8E11-582D7A7BFB08.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/FCF344CE-4029-406C-8E11-582D7A7BFB08_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/FCF344CE-4029-406C-8E11-582D7A7BFB08_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/FDC89D40-DBBF-469B-9FC9-B24A6651FE6A.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/FDC89D40-DBBF-469B-9FC9-B24A6651FE6A_small.png",
    "/opt/luadraws/appscommon/asset/hopsactivity/FDC89D40-DBBF-469B-9FC9-B24A6651FE6A_smallon.png",
    "/opt/luadraws/appscommon/asset/juniperDevice/firetv.png",
    "/opt/luadraws/appscommon/asset/fwUpdate/firmwareupdate.png",
    "/opt/luadraws/appscommon/asset/fwUpdate/firmwareUpdated.png",
    "/opt/luadraws/appscommon/asset/footer/flip.png",
    "/opt/luadraws/appscommon/asset/footer/flip_device.png",
    "/opt/luadraws/appscommon/asset/footer/footermenu.png",
    "/opt/luadraws/appscommon/asset/footer/footermenu_sleeptimer.png",
    "/opt/luadraws/appscommon/asset/footer/forward.png",
    "/opt/luadraws/appscommon/asset/footer/fwUpdate.png",
    "/opt/luadraws/appscommon/asset/notification/game.png",
    "/opt/luadraws/appscommon/content/game_of_thrones.png",
    "/opt/luadraws/appscommon/asset/gesture/gesture_arrow.png",
    "/opt/luadraws/appscommon/asset/gesture/gesture_bg.png",
    "/opt/luadraws/appscommon/asset/gesture/gesture_box.png",
    "/opt/luadraws/appscommon/asset/footer/gesture_cue.png",
    "/opt/luadraws/appscommon/asset/settings/gesture_preview.png",
    "/opt/luadraws/appscommon/asset/header/gesture_pulldown.png",
    "/opt/luadraws/appscommon/asset/gesture/gestureHand.png",
    "/opt/luadraws/appscommon/content/Glee.png",
    "/opt/luadraws/appscommon/content/Grow-Your-Own.png",
    "/opt/luadraws/appscommon/asset/notification/HATemp_bg.png",
    "/opt/luadraws/appscommon/asset/footer/help.png",
    "/opt/luadraws/appscommon/asset/footer/help2.png",
    "/opt/luadraws/appscommon/asset/notification/helpdefaultTv.png",
    "/opt/luadraws/appscommon/asset/juniperDevice/heos.png",
    "/opt/luadraws/appscommon/asset/gesture/hint.png",
    "/opt/luadraws/appscommon/content/icons/hold.png",
    "/opt/luadraws/appscommon/asset/notification/home.png",
    "/opt/luadraws/appscommon/asset/tutorial/hopsactivityCoach.png",
    "/opt/luadraws/appscommon/asset/header/hopscharging.png",
    "/opt/luadraws/appscommon/asset/settings/hopscommands_preview.png",
    "/opt/luadraws/appscommon/asset/hub/hopsdevice_blaster.png",
    "/opt/luadraws/appscommon/asset/hub/hopsdevice_group2.png",
    "/opt/luadraws/appscommon/asset/hub/hopsdevice_group3.png",
    "/opt/luadraws/appscommon/asset/hub/hopsdevice_group4.png",
    "/opt/luadraws/appscommon/asset/tutorial/hopsdeviceCoach.png",
    "/opt/luadraws/appscommon/asset/settings/hopsfavorites_preview.png",
    "/opt/luadraws/appscommon/asset/gesture/hopsgesture_box.png",
    "/opt/luadraws/appscommon/asset/settings/hopsgesture_preview.png",
    "/opt/luadraws/appscommon/asset/header/hopslevel10.png",
    "/opt/luadraws/appscommon/asset/header/hopslevel100.png",
    "/opt/luadraws/appscommon/asset/header/hopslevel20.png",
    "/opt/luadraws/appscommon/asset/header/hopslevel30.png",
    "/opt/luadraws/appscommon/asset/header/hopslevel40.png",
    "/opt/luadraws/appscommon/asset/header/hopslevel50.png",
    "/opt/luadraws/appscommon/asset/header/hopslevel60.png",
    "/opt/luadraws/appscommon/asset/header/hopslevel70.png",
    "/opt/luadraws/appscommon/asset/header/hopslevel80.png",
    "/opt/luadraws/appscommon/asset/header/hopslevel90.png",
    "/opt/luadraws/appscommon/asset/pairing/hopslooking_for_hub.png",
    "/opt/luadraws/appscommon/asset/footer/hopsmenu.png",
    "/opt/luadraws/appscommon/asset/footer/hopsmenu_sleeptimer.png",
    "/opt/luadraws/appscommon/asset/home/hopspower_icon.png",
    "/opt/luadraws/appscommon/asset/pairing/hopsremote_paired.png",
    "/opt/luadraws/appscommon/asset/notification/hopsrflinklost.png",
    "/opt/luadraws/appscommon/asset/notification/hopssaveToHub.png",
    "/opt/luadraws/appscommon/asset/gesture/hopsswipe_1.png",
    "/opt/luadraws/appscommon/asset/gesture/hopsswipe_10.png",
    "/opt/luadraws/appscommon/asset/gesture/hopsswipe_11.png",
    "/opt/luadraws/appscommon/asset/gesture/hopsswipe_2.png",
    "/opt/luadraws/appscommon/asset/gesture/hopsswipe_3.png",
    "/opt/luadraws/appscommon/asset/gesture/hopsswipe_4.png",
    "/opt/luadraws/appscommon/asset/gesture/hopsswipe_5.png",
    "/opt/luadraws/appscommon/asset/gesture/hopsswipe_6.png",
    "/opt/luadraws/appscommon/asset/gesture/hopsswipe_7.png",
    "/opt/luadraws/appscommon/asset/gesture/hopsswipe_8.png",
    "/opt/luadraws/appscommon/asset/gesture/hopsswipe_9.png",
    "/opt/luadraws/appscommon/asset/pairing/hub.png",
    "/opt/luadraws/appscommon/asset/hopsScenesIcons/hue_concentrate.png",
    "/opt/luadraws/appscommon/asset/hopsScenesIcons/hue_energize.png",
    "/opt/luadraws/appscommon/asset/hopsScenesIcons/hue_reading.png",
    "/opt/luadraws/appscommon/asset/hopsScenesIcons/hue_relax.png",
    "/opt/luadraws/appscommon/asset/hopsScenesIcons/hunterdouglas_0.png",
    "/opt/luadraws/appscommon/asset/hopsScenesIcons/hunterdouglas_1.png",
    "/opt/luadraws/appscommon/asset/hopsScenesIcons/hunterdouglas_10.png",
    "/opt/luadraws/appscommon/asset/hopsScenesIcons/hunterdouglas_11.png",
    "/opt/luadraws/appscommon/asset/hopsScenesIcons/hunterdouglas_12.png",
    "/opt/luadraws/appscommon/asset/hopsScenesIcons/hunterdouglas_13.png",
    "/opt/luadraws/appscommon/asset/hopsScenesIcons/hunterdouglas_14.png",
    "/opt/luadraws/appscommon/asset/hopsScenesIcons/hunterdouglas_15.png",
    "/opt/luadraws/appscommon/asset/hopsScenesIcons/hunterdouglas_2.png",
    "/opt/luadraws/appscommon/asset/hopsScenesIcons/hunterdouglas_3.png",
    "/opt/luadraws/appscommon/asset/hopsScenesIcons/hunterdouglas_4.png",
    "/opt/luadraws/appscommon/asset/hopsScenesIcons/hunterdouglas_5.png",
    "/opt/luadraws/appscommon/asset/hopsScenesIcons/hunterdouglas_6.png",
    "/opt/luadraws/appscommon/asset/hopsScenesIcons/hunterdouglas_7.png",
    "/opt/luadraws/appscommon/asset/hopsScenesIcons/hunterdouglas_8.png",
    "/opt/luadraws/appscommon/asset/hopsScenesIcons/hunterdouglas_9.png",
    "/opt/luadraws/appscommon/content/in_treatment.png",
    "/opt/luadraws/appscommon/content/injustice.png",
    "/opt/luadraws/appscommon/content/international_football.png",
    "/opt/luadraws/appscommon/asset/pairing/ir.png",
    "/opt/luadraws/appscommon/content/Justified.png",
    "/opt/luadraws/appscommon/content/icons/keypad.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/lamp.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/lamp_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/lamp_on.png",
    "/opt/luadraws/appscommon/content/leadballoon.png",
    "/opt/luadraws/appscommon/asset/lock/left_arrow.png",
    "/opt/luadraws/appscommon/asset/settings/less.png",
    "/opt/luadraws/appscommon/asset/header/level100.png",
    "/opt/luadraws/appscommon/asset/header/level25.png",
    "/opt/luadraws/appscommon/asset/header/level50.png",
    "/opt/luadraws/appscommon/tde/testhopsbutton/light1.png",
    "/opt/luadraws/appscommon/tde/testhopsbutton/light2.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/lock-icon.png",
    "/opt/luadraws/appscommon/asset/footer/lock.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/lock_lock.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/lock_unlock.png",
    "/opt/luadraws/appscommon/asset/lockscreen.png",
    "/opt/luadraws/appscommon/asset/pairing/looking_for_hub.png",
    "/opt/luadraws/appscommon/asset/header/low-battery.png",
    "/opt/luadraws/appscommon/asset/notification/lowbattery.png",
    "/opt/luadraws/appscommon/asset/menu-bg.png",
    "/opt/luadraws/appscommon/asset/footer/menu.png",
    "/opt/luadraws/appscommon/asset/footer/menu_sleeptimer.png",
    "/opt/luadraws/appscommon/asset/footer/menubg.png",
    "/opt/luadraws/appscommon/tde/testbattery/microusb.png",
    "/opt/luadraws/appscommon/asset/notification/minisystem.png",
    "/opt/luadraws/appscommon/tde/testhopsbutton/minus.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/minus_hover.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/minus_normal.png",
    "/opt/luadraws/appscommon/content/Modern-Family.png",
    "/opt/luadraws/appscommon/asset/settings/more.png",
    "/opt/luadraws/examples/asset/music.png",
    "/opt/luadraws/appscommon/asset/mute.png",
    "/opt/luadraws/appscommon/asset/notification/myharmony.png",
    "/opt/luadraws/appscommon/asset/fwUpdate/hops/myHarmonyBlocking.png",
    "/opt/luadraws/appscommon/asset/fwUpdate/hops/myharmonyDismiss.png",
    "/opt/luadraws/appscommon/content/ncis.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/nest_away.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/nestprotect_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/nestprotect_on.png",
    "/opt/luadraws/appscommon/asset/pairing/nexusplayer_pairing.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/nofavoriteconfig.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/nofavorites.png",
    "/opt/luadraws/appscommon/asset/gesture/number.png",
    "/opt/luadraws/appscommon/asset/commands/numpad.png",
    "/opt/luadraws/appscommon/asset/numpad/numpad_outline.png",
    "/opt/luadraws/appscommon/asset/settings/numpad_preview.png",
    "/opt/luadraws/appscommon/asset/notification/off_bg.png",
    "/opt/luadraws/appscommon/asset/notification/ok.png",
    "/opt/luadraws/appscommon/asset/notification/oldsync.png",
    "/opt/luadraws/appscommon/asset/notification/on_bg.png",
    "/opt/luadraws/appscommon/asset/notification/onoff_drag.png",
    "/opt/luadraws/appscommon/asset/notification/oob_img.png",
    "/opt/luadraws/appscommon/asset/fwUpdate/oobApp.png",
    "/opt/luadraws/appscommon/content/Outlaw.png",
    "/opt/luadraws/appscommon/tde/testhopsbutton/pause.png",
    "/opt/luadraws/appscommon/asset/tutorial/pc_hops.png",
    "/opt/luadraws/appscommon/asset/tutorial/pc_remote.png",
    "/opt/luadraws/appscommon/asset/tutorial/pc_wifi_hops.png",
    "/opt/luadraws/appscommon/asset/tutorial/pc_wifi_remote.png",
    "/opt/luadraws/appscommon/tde/testhopsbutton/play.png",
    "/opt/luadraws/examples/asset/playgame.png",
    "/opt/luadraws/appscommon/asset/commands/playpause.png",
    "/opt/luadraws/appscommon/tde/testhopsbutton/plug1.png",
    "/opt/luadraws/appscommon/tde/testhopsbutton/plug2.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/plug_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/plug_on.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/pluggroup_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/pluggroup_on.png",
    "/opt/luadraws/appscommon/tde/testhopsbutton/plus.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/plus_hover.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/plus_normal.png",
    "/opt/luadraws/appscommon/content/poor_kids.png",
    "/opt/luadraws/appscommon/content/Popstar-to-Operastar.png",
    "/opt/luadraws/appscommon/content/icons/power.png",
    "/opt/luadraws/appscommon/asset/home/power_icon.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/power_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/power_on.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/presence_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/presence_on.png",
    "/opt/luadraws/appscommon/asset/notification/projector.png",
    "/opt/luadraws/appscommon/asset/juniperDevice/ps.png",
    "/opt/luadraws/appscommon/asset/pairing/ps3.png",
    "/opt/luadraws/appscommon/asset/pairing/ps4.png",
    "/opt/luadraws/appscommon/content/psychoville.png",
    "/opt/luadraws/appscommon/asset/footer/pull_down.png",
    "/opt/luadraws/appscommon/asset/footer/pull_up.png",
    "/opt/luadraws/appscommon/asset/footer/pulldown_arrow.png",
    "/opt/luadraws/appscommon/asset/footer/pullup_arrow.png",
    "/opt/luadraws/appscommon/asset/notification/pvr.png",
    "/opt/luadraws/appscommon/content/rambo.png",
    "/opt/luadraws/appscommon/tde/testhopsbutton/record.png",
    "/opt/luadraws/appscommon/asset/header/red.png",
    "/opt/luadraws/appscommon/asset/pairing/remote_paired.png",
    "/opt/luadraws/appscommon/asset/edit/remove.png",
    "/opt/luadraws/appscommon/asset/edit/reorder.png",
    "/opt/luadraws/appscommon/asset/edit/reorder_old.png",
    "/opt/luadraws/appscommon/tde/testhopsbutton/rewind.png",
    "/opt/luadraws/appscommon/asset/notification/rflinklost.png",
    "/opt/luadraws/appscommon/asset/lock/right_arrow.png",
    "/opt/luadraws/appscommon/content/role_models.png",
    "/opt/luadraws/appscommon/content/rubicon.png",
    "/opt/luadraws/appscommon/asset/notification/satellite.png",
    "/opt/luadraws/appscommon/asset/notification/saveToHub.png",
    "/opt/luadraws/appscommon/content/saving_private_ryan.png",
    "/opt/luadraws/appscommon/asset/hopsHomeAutomation/scene-default_hops.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/scene-default_jrf.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/scene_icon.png",
    "/opt/luadraws/appscommon/content/scott_n_bailey.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/sensor_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/sensor_on.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/separator.png",
    "/opt/luadraws/appscommon/asset/commands/sequence.png",
    "/opt/luadraws/appscommon/asset/juniperactivity/settings.png",
    "/opt/luadraws/appscommon/asset/juniperDevice/shield.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/slidelock.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/slideunlock.png",
    "/opt/luadraws/appscommon/asset/juniperDevice/sonos.png",
    "/opt/luadraws/appscommon/content/stargate_universe.png",
    "/opt/luadraws/appscommon/asset/firstTimeSync/step1.png",
    "/opt/luadraws/appscommon/asset/firstTimeSync/step2.png",
    "/opt/luadraws/appscommon/asset/firstTimeSync/step3.png",
    "/opt/luadraws/appscommon/tde/testhopsbutton/stop.png",
    "/opt/luadraws/appscommon/asset/gesture/swipe_1.png",
    "/opt/luadraws/appscommon/asset/gesture/swipe_10.png",
    "/opt/luadraws/appscommon/asset/gesture/swipe_11.png",
    "/opt/luadraws/appscommon/asset/gesture/swipe_2.png",
    "/opt/luadraws/appscommon/asset/gesture/swipe_3.png",
    "/opt/luadraws/appscommon/asset/gesture/swipe_4.png",
    "/opt/luadraws/appscommon/asset/gesture/swipe_5.png",
    "/opt/luadraws/appscommon/asset/gesture/swipe_6.png",
    "/opt/luadraws/appscommon/asset/gesture/swipe_7.png",
    "/opt/luadraws/appscommon/asset/gesture/swipe_8.png",
    "/opt/luadraws/appscommon/asset/gesture/swipe_9.png",
    "/opt/luadraws/appscommon/asset/notification/switch.png",
    "/opt/luadraws/appscommon/asset/notification/sync.png",
    "/opt/luadraws/appscommon/asset/settings/text_btn_hover.png",
    "/opt/luadraws/appscommon/content/the-cleverest_child_n_me.png",
    "/opt/luadraws/appscommon/content/The-Fairy.png",
    "/opt/luadraws/appscommon/content/the_apprentice.png",
    "/opt/luadraws/appscommon/content/the_mentalist.png",
    "/opt/luadraws/appscommon/content/the_shadow_line.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/thermostat_big.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/thermostat_off.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/thermostat_on.png",
    "/opt/luadraws/appscommon/content/theroyal.png",
    "/opt/luadraws/appscommon/asset/settings/tick.png",
    "/opt/luadraws/appscommon/asset/notification/timeout.png",
    "/opt/luadraws/appscommon/asset/footer/tips.png",
    "/opt/luadraws/appscommon/asset/footer/toolbarBG.png",
    "/opt/luadraws/appscommon/asset/footer/toolbarBGwithBlackLine.png",
    "/opt/luadraws/appscommon/asset/footer/toolbarBlackLine.png",
    "/opt/luadraws/appscommon/asset/notification/tv.png",
    "/opt/luadraws/appscommon/asset/notification/tvcam.png",
    "/opt/luadraws/appscommon/asset/pairing/unable_to_pair.png",
    "/opt/luadraws/appscommon/asset/footer/Uparrow.png",
    "/opt/luadraws/appscommon/asset/fwUpdate/updatingFirmware.png",
    "/opt/luadraws/appscommon/asset/header/usb.png",
    "/opt/luadraws/appscommon/asset/volume.png",
    "/opt/luadraws/appscommon/tde/testbattery/wall-adapter.png",
    "/opt/luadraws/examples/asset/watchtv.png",
    "/opt/luadraws/appscommon/asset/juniperHomeAutomation/waterheater_off.png",
    "/opt/luadraws/appscommon/asset/hopsHomeAutomation/white_line.png",
    "/opt/luadraws/appscommon/asset/pairing/wii.png",
    "/opt/luadraws/appscommon/asset/gesture/wii_bg.png",
    "/opt/luadraws/appscommon/asset/gesture/wii_cursor.png",
    "/opt/luadraws/appscommon/asset/footer/wiihome.png",
    "/opt/luadraws/appscommon/asset/pairing/wiiu.png",
    "/opt/luadraws/appscommon/asset/tutorial/wrong.png",
    "/opt/luadraws/appscommon/content/x-men_the_last_stand.png",
    "/opt/luadraws/appscommon/asset/juniperDevice/xbox.png",
    "/opt/luadraws/appscommon/content/icons/zoom.png",
};

const char *get_stock_icon_path(uint16_t stock_id) {
    if (stock_id >= 1 && stock_id <= TOTAL_STOCK_ICONS) {
        return s_stock_icon_paths[stock_id];
    }
    return NULL;
}

typedef struct {
    uint16_t key_off;
    uint16_t id;
} icon_lookup_t;

static const char s_icon_lookup_keys[] =
    "0\0" "0.png\0" "013a19aa-dfb1-40e8-80a3-773c7a0ae986\0" "013a19aa-dfb1-40e8-80a3-773c7a0ae986.png\0"
    "013a19aa-dfb1-40e8-80a3-773c7a0ae986_small\0" "013a19aa-dfb1-40e8-80a3-773c7a0ae986_small.png\0" "013a19aa-dfb1-40e8-80a3-773c7a0ae986_smallon\0" "013a19aa-dfb1-40e8-80a3-773c7a0ae986_smallon.png\0"
    "01d34356-613c-45f3-935d-4bf763ae4f4b\0" "01d34356-613c-45f3-935d-4bf763ae4f4b.png\0" "01d34356-613c-45f3-935d-4bf763ae4f4b_small\0" "01d34356-613c-45f3-935d-4bf763ae4f4b_small.png\0"
    "01d34356-613c-45f3-935d-4bf763ae4f4b_smallon\0" "01d34356-613c-45f3-935d-4bf763ae4f4b_smallon.png\0" "053fa80a-458f-4ea9-85e5-b2f7db1c7052\0" "053fa80a-458f-4ea9-85e5-b2f7db1c7052.png\0"
    "053fa80a-458f-4ea9-85e5-b2f7db1c7052_small\0" "053fa80a-458f-4ea9-85e5-b2f7db1c7052_small.png\0" "053fa80a-458f-4ea9-85e5-b2f7db1c7052_smallon\0" "053fa80a-458f-4ea9-85e5-b2f7db1c7052_smallon.png\0"
    "085a8031-090d-4052-bb5f-c7809dce8665\0" "085a8031-090d-4052-bb5f-c7809dce8665.png\0" "085a8031-090d-4052-bb5f-c7809dce8665_small\0" "085a8031-090d-4052-bb5f-c7809dce8665_small.png\0"
    "085a8031-090d-4052-bb5f-c7809dce8665_smallon\0" "085a8031-090d-4052-bb5f-c7809dce8665_smallon.png\0" "0d75b8c1-3ee5-40c2-995e-34c8adedaaa4\0" "0d75b8c1-3ee5-40c2-995e-34c8adedaaa4.png\0"
    "0d75b8c1-3ee5-40c2-995e-34c8adedaaa4_small\0" "0d75b8c1-3ee5-40c2-995e-34c8adedaaa4_small.png\0" "0d75b8c1-3ee5-40c2-995e-34c8adedaaa4_smallon\0" "0d75b8c1-3ee5-40c2-995e-34c8adedaaa4_smallon.png\0"
    "0df1488a-eedb-40ec-8bc7-b87e16e13dc2\0" "0df1488a-eedb-40ec-8bc7-b87e16e13dc2.png\0" "0df1488a-eedb-40ec-8bc7-b87e16e13dc2_small\0" "0df1488a-eedb-40ec-8bc7-b87e16e13dc2_small.png\0"
    "0df1488a-eedb-40ec-8bc7-b87e16e13dc2_smallon\0" "0df1488a-eedb-40ec-8bc7-b87e16e13dc2_smallon.png\0" "0e588723-18da-4df7-978f-0306f601fe28\0" "0e588723-18da-4df7-978f-0306f601fe28.png\0"
    "0e588723-18da-4df7-978f-0306f601fe28_small\0" "0e588723-18da-4df7-978f-0306f601fe28_small.png\0" "0e588723-18da-4df7-978f-0306f601fe28_smallon\0" "0e588723-18da-4df7-978f-0306f601fe28_smallon.png\0"
    "0f40f257-68c8-4f24-9561-3cb3441da395\0" "0f40f257-68c8-4f24-9561-3cb3441da395.png\0" "0f40f257-68c8-4f24-9561-3cb3441da395_small\0" "0f40f257-68c8-4f24-9561-3cb3441da395_small.png\0"
    "0f40f257-68c8-4f24-9561-3cb3441da395_smallon\0" "0f40f257-68c8-4f24-9561-3cb3441da395_smallon.png\0" "1\0" "1.png\0"
    "10\0" "10.png\0" "100\0" "100.png\0"
    "101\0" "101.png\0" "104\0" "104.png\0"
    "105\0" "105.png\0" "106\0" "106.png\0"
    "111\0" "111.png\0" "112\0" "112.png\0"
    "113\0" "113.png\0" "114\0" "114.png\0"
    "115\0" "115.png\0" "116\0" "116.png\0"
    "117\0" "117.png\0" "118\0" "118.png\0"
    "119\0" "119.png\0" "120\0" "120.png\0"
    "121\0" "121.png\0" "123\0" "123.png\0"
    "125\0" "125.png\0" "127\0" "127.png\0"
    "128\0" "128.png\0" "130\0" "130.png\0"
    "131\0" "131.png\0" "134\0" "134.png\0"
    "135\0" "135.png\0" "14\0" "14.png\0"
    "140\0" "140.png\0" "141\0" "141.png\0"
    "142\0" "142.png\0" "143\0" "143.png\0"
    "144\0" "144.png\0" "145\0" "145.png\0"
    "147\0" "147.png\0" "149\0" "149.png\0"
    "150\0" "150.png\0" "153\0" "153.png\0"
    "158\0" "158.png\0" "159\0" "159.png\0"
    "16\0" "16.png\0" "160\0" "160.png\0"
    "161\0" "161.png\0" "162\0" "162.png\0"
    "163\0" "163.png\0" "166\0" "166.png\0"
    "171\0" "171.png\0" "172\0" "172.png\0"
    "173\0" "173.png\0" "1861d98d-b831-4dd7-96dd-58fd0ea1b045\0" "1861d98d-b831-4dd7-96dd-58fd0ea1b045.png\0"
    "1861d98d-b831-4dd7-96dd-58fd0ea1b045_small\0" "1861d98d-b831-4dd7-96dd-58fd0ea1b045_small.png\0" "1861d98d-b831-4dd7-96dd-58fd0ea1b045_smallon\0" "1861d98d-b831-4dd7-96dd-58fd0ea1b045_smallon.png\0"
    "193\0" "193.png\0" "195\0" "195.png\0"
    "196\0" "196.png\0" "197\0" "197.png\0"
    "1978f30f-e27f-4126-b622-fc230936ae2f\0" "1978f30f-e27f-4126-b622-fc230936ae2f.png\0" "1978f30f-e27f-4126-b622-fc230936ae2f_small\0" "1978f30f-e27f-4126-b622-fc230936ae2f_small.png\0"
    "1978f30f-e27f-4126-b622-fc230936ae2f_smallon\0" "1978f30f-e27f-4126-b622-fc230936ae2f_smallon.png\0" "2\0" "2.png\0"
    "200\0" "200.png\0" "201\0" "201.png\0"
    "203\0" "203.png\0" "204\0" "204.png\0"
    "204f0071-4b64-4577-bda9-e726d6480abf\0" "204f0071-4b64-4577-bda9-e726d6480abf.png\0" "204f0071-4b64-4577-bda9-e726d6480abf_small\0" "204f0071-4b64-4577-bda9-e726d6480abf_small.png\0"
    "204f0071-4b64-4577-bda9-e726d6480abf_smallon\0" "204f0071-4b64-4577-bda9-e726d6480abf_smallon.png\0" "207\0" "207.png\0"
    "209\0" "209.png\0" "210\0" "210.png\0"
    "212\0" "212.png\0" "215\0" "215.png\0"
    "21aa7d88-e238-49b3-9933-276232b7dc6c\0" "21aa7d88-e238-49b3-9933-276232b7dc6c.png\0" "21aa7d88-e238-49b3-9933-276232b7dc6c_small\0" "21aa7d88-e238-49b3-9933-276232b7dc6c_small.png\0"
    "21aa7d88-e238-49b3-9933-276232b7dc6c_smallon\0" "21aa7d88-e238-49b3-9933-276232b7dc6c_smallon.png\0" "223\0" "223.png\0"
    "225\0" "225.png\0" "226\0" "226.png\0"
    "227\0" "227.png\0" "228\0" "228.png\0"
    "229\0" "229.png\0" "230\0" "230.png\0"
    "231\0" "231.png\0" "234\0" "234.png\0"
    "237\0" "237.png\0" "257c953f-b575-4f4d-8429-f8eaa1de8241\0" "257c953f-b575-4f4d-8429-f8eaa1de8241.png\0"
    "257c953f-b575-4f4d-8429-f8eaa1de8241_off\0" "257c953f-b575-4f4d-8429-f8eaa1de8241_off.png\0" "257c953f-b575-4f4d-8429-f8eaa1de8241_on\0" "257c953f-b575-4f4d-8429-f8eaa1de8241_on.png\0"
    "257c953f-b575-4f4d-8429-f8eaa1de8241_small\0" "257c953f-b575-4f4d-8429-f8eaa1de8241_small.png\0" "257c953f-b575-4f4d-8429-f8eaa1de8241_smallon\0" "257c953f-b575-4f4d-8429-f8eaa1de8241_smallon.png\0"
    "259\0" "259.png\0" "260\0" "260.png\0"
    "261\0" "261.png\0" "262\0" "262.png\0"
    "267\0" "267.png\0" "268\0" "268.png\0"
    "269\0" "269.png\0" "27-dresses\0" "27-dresses.png\0"
    "270\0" "270.png\0" "27bbf517-b5ea-46ce-8155-08f6d48e0bce\0" "27bbf517-b5ea-46ce-8155-08f6d48e0bce.png\0"
    "27bbf517-b5ea-46ce-8155-08f6d48e0bce_small\0" "27bbf517-b5ea-46ce-8155-08f6d48e0bce_small.png\0" "27bbf517-b5ea-46ce-8155-08f6d48e0bce_smallon\0" "27bbf517-b5ea-46ce-8155-08f6d48e0bce_smallon.png\0"
    "29281b8d-fc8d-4c13-89c4-60705b8429f9\0" "29281b8d-fc8d-4c13-89c4-60705b8429f9.png\0" "29281b8d-fc8d-4c13-89c4-60705b8429f9_small\0" "29281b8d-fc8d-4c13-89c4-60705b8429f9_small.png\0"
    "29281b8d-fc8d-4c13-89c4-60705b8429f9_smallon\0" "29281b8d-fc8d-4c13-89c4-60705b8429f9_smallon.png\0" "3\0" "3.png\0"
    "31179e2f-bd17-48e9-95c0-22ceb36c6188\0" "31179e2f-bd17-48e9-95c0-22ceb36c6188.png\0" "31179e2f-bd17-48e9-95c0-22ceb36c6188_small\0" "31179e2f-bd17-48e9-95c0-22ceb36c6188_small.png\0"
    "31179e2f-bd17-48e9-95c0-22ceb36c6188_smallon\0" "31179e2f-bd17-48e9-95c0-22ceb36c6188_smallon.png\0" "311d40b5-6cf9-4da2-8820-e17012b852a1\0" "311d40b5-6cf9-4da2-8820-e17012b852a1.png\0"
    "311d40b5-6cf9-4da2-8820-e17012b852a1_small\0" "311d40b5-6cf9-4da2-8820-e17012b852a1_small.png\0" "311d40b5-6cf9-4da2-8820-e17012b852a1_smallon\0" "311d40b5-6cf9-4da2-8820-e17012b852a1_smallon.png\0"
    "32\0" "32.png\0" "33\0" "33.png\0"
    "349826b4-fa41-4af4-b032-d5280b1363ac\0" "349826b4-fa41-4af4-b032-d5280b1363ac.png\0" "349826b4-fa41-4af4-b032-d5280b1363ac_off\0" "349826b4-fa41-4af4-b032-d5280b1363ac_off.png\0"
    "349826b4-fa41-4af4-b032-d5280b1363ac_on\0" "349826b4-fa41-4af4-b032-d5280b1363ac_on.png\0" "349826b4-fa41-4af4-b032-d5280b1363ac_small\0" "349826b4-fa41-4af4-b032-d5280b1363ac_small.png\0"
    "349826b4-fa41-4af4-b032-d5280b1363ac_smallon\0" "349826b4-fa41-4af4-b032-d5280b1363ac_smallon.png\0" "36\0" "36.png\0"
    "363ce48c-b589-48fa-99d9-6ae5056c1e9c\0" "363ce48c-b589-48fa-99d9-6ae5056c1e9c.png\0" "363ce48c-b589-48fa-99d9-6ae5056c1e9c_small\0" "363ce48c-b589-48fa-99d9-6ae5056c1e9c_small.png\0"
    "363ce48c-b589-48fa-99d9-6ae5056c1e9c_smallon\0" "363ce48c-b589-48fa-99d9-6ae5056c1e9c_smallon.png\0" "36d512d1-9f0b-4084-89a1-63b6947e9587\0" "36d512d1-9f0b-4084-89a1-63b6947e9587.png\0"
    "36d512d1-9f0b-4084-89a1-63b6947e9587_small\0" "36d512d1-9f0b-4084-89a1-63b6947e9587_small.png\0" "36d512d1-9f0b-4084-89a1-63b6947e9587_smallon\0" "36d512d1-9f0b-4084-89a1-63b6947e9587_smallon.png\0"
    "37\0" "37.png\0" "38\0" "38.png\0"
    "39\0" "39.png\0" "3aebfa09-de9a-46f5-86fb-ac5e585295fb\0" "3aebfa09-de9a-46f5-86fb-ac5e585295fb.png\0"
    "3aebfa09-de9a-46f5-86fb-ac5e585295fb_small\0" "3aebfa09-de9a-46f5-86fb-ac5e585295fb_small.png\0" "3aebfa09-de9a-46f5-86fb-ac5e585295fb_smallon\0" "3aebfa09-de9a-46f5-86fb-ac5e585295fb_smallon.png\0"
    "3bf99e7b-9904-4afa-8d3d-7337cd8e9bfd\0" "3bf99e7b-9904-4afa-8d3d-7337cd8e9bfd.png\0" "3bf99e7b-9904-4afa-8d3d-7337cd8e9bfd_small\0" "3bf99e7b-9904-4afa-8d3d-7337cd8e9bfd_small.png\0"
    "3bf99e7b-9904-4afa-8d3d-7337cd8e9bfd_smallon\0" "3bf99e7b-9904-4afa-8d3d-7337cd8e9bfd_smallon.png\0" "3d057f31-87ad-4ad5-bcfd-453403a21d29\0" "3d057f31-87ad-4ad5-bcfd-453403a21d29.png\0"
    "3d057f31-87ad-4ad5-bcfd-453403a21d29_small\0" "3d057f31-87ad-4ad5-bcfd-453403a21d29_small.png\0" "3d057f31-87ad-4ad5-bcfd-453403a21d29_smallon\0" "3d057f31-87ad-4ad5-bcfd-453403a21d29_smallon.png\0"
    "3d423017-ba9e-4132-a885-69222cfe4842\0" "3d423017-ba9e-4132-a885-69222cfe4842.png\0" "3d423017-ba9e-4132-a885-69222cfe4842_small\0" "3d423017-ba9e-4132-a885-69222cfe4842_small.png\0"
    "3d423017-ba9e-4132-a885-69222cfe4842_smallon\0" "3d423017-ba9e-4132-a885-69222cfe4842_smallon.png\0" "3fb5eead-419d-472f-8232-3bbbed1f4874\0" "3fb5eead-419d-472f-8232-3bbbed1f4874.png\0"
    "3fb5eead-419d-472f-8232-3bbbed1f4874_small\0" "3fb5eead-419d-472f-8232-3bbbed1f4874_small.png\0" "3fb5eead-419d-472f-8232-3bbbed1f4874_smallon\0" "3fb5eead-419d-472f-8232-3bbbed1f4874_smallon.png\0"
    "4\0" "4.png\0" "40\0" "40.png\0"
    "41\0" "41.png\0" "41bf3aa6-da1d-4115-a225-e99f475d7dc7\0" "41bf3aa6-da1d-4115-a225-e99f475d7dc7.png\0"
    "41bf3aa6-da1d-4115-a225-e99f475d7dc7_small\0" "41bf3aa6-da1d-4115-a225-e99f475d7dc7_small.png\0" "41bf3aa6-da1d-4115-a225-e99f475d7dc7_smallon\0" "41bf3aa6-da1d-4115-a225-e99f475d7dc7_smallon.png\0"
    "42\0" "42.png\0" "43\0" "43.png\0"
    "44\0" "44.png\0" "46700828-34b6-42b9-9d6a-968bc681172a\0" "46700828-34b6-42b9-9d6a-968bc681172a.png\0"
    "46700828-34b6-42b9-9d6a-968bc681172a_small\0" "46700828-34b6-42b9-9d6a-968bc681172a_small.png\0" "46700828-34b6-42b9-9d6a-968bc681172a_smallon\0" "46700828-34b6-42b9-9d6a-968bc681172a_smallon.png\0"
    "468668ab-2587-4662-9e89-cf66bd70f314\0" "468668ab-2587-4662-9e89-cf66bd70f314.png\0" "468668ab-2587-4662-9e89-cf66bd70f314_small\0" "468668ab-2587-4662-9e89-cf66bd70f314_small.png\0"
    "468668ab-2587-4662-9e89-cf66bd70f314_smallon\0" "468668ab-2587-4662-9e89-cf66bd70f314_smallon.png\0" "49\0" "49.png\0"
    "4a703d51-717d-4bd3-8457-3442879a7dcc\0" "4a703d51-717d-4bd3-8457-3442879a7dcc.png\0" "4a703d51-717d-4bd3-8457-3442879a7dcc_small\0" "4a703d51-717d-4bd3-8457-3442879a7dcc_small.png\0"
    "4a703d51-717d-4bd3-8457-3442879a7dcc_smallon\0" "4a703d51-717d-4bd3-8457-3442879a7dcc_smallon.png\0" "4ae30392-221f-4718-9e17-ace55f27cd3d\0" "4ae30392-221f-4718-9e17-ace55f27cd3d.png\0"
    "4ae30392-221f-4718-9e17-ace55f27cd3d_off\0" "4ae30392-221f-4718-9e17-ace55f27cd3d_off.png\0" "4ae30392-221f-4718-9e17-ace55f27cd3d_on\0" "4ae30392-221f-4718-9e17-ace55f27cd3d_on.png\0"
    "4ae30392-221f-4718-9e17-ace55f27cd3d_small\0" "4ae30392-221f-4718-9e17-ace55f27cd3d_small.png\0" "4ae30392-221f-4718-9e17-ace55f27cd3d_smallon\0" "4ae30392-221f-4718-9e17-ace55f27cd3d_smallon.png\0"
    "4d002443-a954-47c3-98c5-f24e53b1e628\0" "4d002443-a954-47c3-98c5-f24e53b1e628.png\0" "4d002443-a954-47c3-98c5-f24e53b1e628_small\0" "4d002443-a954-47c3-98c5-f24e53b1e628_small.png\0"
    "4d002443-a954-47c3-98c5-f24e53b1e628_smallon\0" "4d002443-a954-47c3-98c5-f24e53b1e628_smallon.png\0" "5\0" "5.png\0"
    "50\0" "50.png\0" "500\0" "500.png\0"
    "50ea2de1-d490-4c34-bda9-f93b5b4342fc\0" "50ea2de1-d490-4c34-bda9-f93b5b4342fc.png\0" "50ea2de1-d490-4c34-bda9-f93b5b4342fc_small\0" "50ea2de1-d490-4c34-bda9-f93b5b4342fc_small.png\0"
    "50ea2de1-d490-4c34-bda9-f93b5b4342fc_smallon\0" "50ea2de1-d490-4c34-bda9-f93b5b4342fc_smallon.png\0" "5180221e-8f0c-459e-a61c-6d6e02bb2a0c\0" "5180221e-8f0c-459e-a61c-6d6e02bb2a0c.png\0"
    "5180221e-8f0c-459e-a61c-6d6e02bb2a0c_small\0" "5180221e-8f0c-459e-a61c-6d6e02bb2a0c_small.png\0" "5180221e-8f0c-459e-a61c-6d6e02bb2a0c_smallon\0" "5180221e-8f0c-459e-a61c-6d6e02bb2a0c_smallon.png\0"
    "5248477c-d901-49e0-a8a6-24f212443817\0" "5248477c-d901-49e0-a8a6-24f212443817.png\0" "5248477c-d901-49e0-a8a6-24f212443817_small\0" "5248477c-d901-49e0-a8a6-24f212443817_small.png\0"
    "5248477c-d901-49e0-a8a6-24f212443817_smallon\0" "5248477c-d901-49e0-a8a6-24f212443817_smallon.png\0" "53\0" "53.png\0"
    "53469038-7e1c-4241-b9bd-bae95cc0509c\0" "53469038-7e1c-4241-b9bd-bae95cc0509c.png\0" "53469038-7e1c-4241-b9bd-bae95cc0509c_small\0" "53469038-7e1c-4241-b9bd-bae95cc0509c_small.png\0"
    "53469038-7e1c-4241-b9bd-bae95cc0509c_smallon\0" "53469038-7e1c-4241-b9bd-bae95cc0509c_smallon.png\0" "56887e6f-3c8c-4fb5-b25f-ca027e8cbc3c_small\0" "56887e6f-3c8c-4fb5-b25f-ca027e8cbc3c_small.png\0"
    "57\0" "57.png\0" "58\0" "58.png\0"
    "58df2164-056e-4965-a911-cae9621e0885\0" "58df2164-056e-4965-a911-cae9621e0885.png\0" "58df2164-056e-4965-a911-cae9621e0885_small\0" "58df2164-056e-4965-a911-cae9621e0885_small.png\0"
    "58df2164-056e-4965-a911-cae9621e0885_smallon\0" "58df2164-056e-4965-a911-cae9621e0885_smallon.png\0" "5bbc2bc3-551a-493b-b374-3ec77eb5b1eb\0" "5bbc2bc3-551a-493b-b374-3ec77eb5b1eb.png\0"
    "5bbc2bc3-551a-493b-b374-3ec77eb5b1eb_small\0" "5bbc2bc3-551a-493b-b374-3ec77eb5b1eb_small.png\0" "5bbc2bc3-551a-493b-b374-3ec77eb5b1eb_smallon\0" "5bbc2bc3-551a-493b-b374-3ec77eb5b1eb_smallon.png\0"
    "5be0f80a-d144-40b0-a467-b67a7633282a\0" "5be0f80a-d144-40b0-a467-b67a7633282a.png\0" "5be0f80a-d144-40b0-a467-b67a7633282a_small\0" "5be0f80a-d144-40b0-a467-b67a7633282a_small.png\0"
    "5be0f80a-d144-40b0-a467-b67a7633282a_smallon\0" "5be0f80a-d144-40b0-a467-b67a7633282a_smallon.png\0" "5f5e0c9d-1d5a-4f6f-9dd4-243afccd8285\0" "5f5e0c9d-1d5a-4f6f-9dd4-243afccd8285.png\0"
    "5f5e0c9d-1d5a-4f6f-9dd4-243afccd8285_small\0" "5f5e0c9d-1d5a-4f6f-9dd4-243afccd8285_small.png\0" "5f5e0c9d-1d5a-4f6f-9dd4-243afccd8285_smallon\0" "5f5e0c9d-1d5a-4f6f-9dd4-243afccd8285_smallon.png\0"
    "6\0" "6.png\0" "602\0" "602.png\0"
    "62\0" "62.png\0" "6231922f-ab2e-4ae1-a111-41b09b6f3e08\0" "6231922f-ab2e-4ae1-a111-41b09b6f3e08.png\0"
    "6231922f-ab2e-4ae1-a111-41b09b6f3e08_off\0" "6231922f-ab2e-4ae1-a111-41b09b6f3e08_off.png\0" "6231922f-ab2e-4ae1-a111-41b09b6f3e08_on\0" "6231922f-ab2e-4ae1-a111-41b09b6f3e08_on.png\0"
    "6231922f-ab2e-4ae1-a111-41b09b6f3e08_small\0" "6231922f-ab2e-4ae1-a111-41b09b6f3e08_small.png\0" "6231922f-ab2e-4ae1-a111-41b09b6f3e08_smallon\0" "6231922f-ab2e-4ae1-a111-41b09b6f3e08_smallon.png\0"
    "63\0" "63.png\0" "63677e44-c3ac-46cb-873d-e948bb64a727\0" "63677e44-c3ac-46cb-873d-e948bb64a727.png\0"
    "63677e44-c3ac-46cb-873d-e948bb64a727_small\0" "63677e44-c3ac-46cb-873d-e948bb64a727_small.png\0" "63677e44-c3ac-46cb-873d-e948bb64a727_smallon\0" "63677e44-c3ac-46cb-873d-e948bb64a727_smallon.png\0"
    "64\0" "64.png\0" "64657363-41a2-4ebd-a5fd-ba7cf83de4d3\0" "64657363-41a2-4ebd-a5fd-ba7cf83de4d3.png\0"
    "64657363-41a2-4ebd-a5fd-ba7cf83de4d3_small\0" "64657363-41a2-4ebd-a5fd-ba7cf83de4d3_small.png\0" "64657363-41a2-4ebd-a5fd-ba7cf83de4d3_smallon\0" "64657363-41a2-4ebd-a5fd-ba7cf83de4d3_smallon.png\0"
    "65\0" "65.png\0" "66\0" "66.png\0"
    "67\0" "67.png\0" "68\0" "68.png\0"
    "68aa6991-a06f-49fa-9be6-fe882e03d979\0" "68aa6991-a06f-49fa-9be6-fe882e03d979.png\0" "68aa6991-a06f-49fa-9be6-fe882e03d979_off\0" "68aa6991-a06f-49fa-9be6-fe882e03d979_off.png\0"
    "68aa6991-a06f-49fa-9be6-fe882e03d979_on\0" "68aa6991-a06f-49fa-9be6-fe882e03d979_on.png\0" "68aa6991-a06f-49fa-9be6-fe882e03d979_small\0" "68aa6991-a06f-49fa-9be6-fe882e03d979_small.png\0"
    "68aa6991-a06f-49fa-9be6-fe882e03d979_smallon\0" "68aa6991-a06f-49fa-9be6-fe882e03d979_smallon.png\0" "69\0" "69.png\0"
    "6d621a24-72d6-4ccd-8ed8-1114b52952ae\0" "6d621a24-72d6-4ccd-8ed8-1114b52952ae.png\0" "6d621a24-72d6-4ccd-8ed8-1114b52952ae_small\0" "6d621a24-72d6-4ccd-8ed8-1114b52952ae_small.png\0"
    "6d621a24-72d6-4ccd-8ed8-1114b52952ae_smallon\0" "6d621a24-72d6-4ccd-8ed8-1114b52952ae_smallon.png\0" "6e24f18e-ea94-4a87-a4ae-1f2faf1a1099\0" "6e24f18e-ea94-4a87-a4ae-1f2faf1a1099.png\0"
    "6e24f18e-ea94-4a87-a4ae-1f2faf1a1099_small\0" "6e24f18e-ea94-4a87-a4ae-1f2faf1a1099_small.png\0" "6e24f18e-ea94-4a87-a4ae-1f2faf1a1099_smallon\0" "6e24f18e-ea94-4a87-a4ae-1f2faf1a1099_smallon.png\0"
    "6ebd03b8-c815-48be-adbb-d36e06caac5e\0" "6ebd03b8-c815-48be-adbb-d36e06caac5e.png\0" "6ebd03b8-c815-48be-adbb-d36e06caac5e_small\0" "6ebd03b8-c815-48be-adbb-d36e06caac5e_small.png\0"
    "6ebd03b8-c815-48be-adbb-d36e06caac5e_smallon\0" "6ebd03b8-c815-48be-adbb-d36e06caac5e_smallon.png\0" "7\0" "7.png\0"
    "70\0" "70.png\0" "71\0" "71.png\0"
    "718b691b-df39-4787-989d-eab9d39d595e\0" "718b691b-df39-4787-989d-eab9d39d595e.png\0" "718b691b-df39-4787-989d-eab9d39d595e_small\0" "718b691b-df39-4787-989d-eab9d39d595e_small.png\0"
    "718b691b-df39-4787-989d-eab9d39d595e_smallon\0" "718b691b-df39-4787-989d-eab9d39d595e_smallon.png\0" "72\0" "72.png\0"
    "72d0aab4-2ed8-4644-84d2-0031bdae356e\0" "72d0aab4-2ed8-4644-84d2-0031bdae356e.png\0" "72d0aab4-2ed8-4644-84d2-0031bdae356e_small\0" "72d0aab4-2ed8-4644-84d2-0031bdae356e_small.png\0"
    "72d0aab4-2ed8-4644-84d2-0031bdae356e_smallon\0" "72d0aab4-2ed8-4644-84d2-0031bdae356e_smallon.png\0" "74\0" "74.png\0"
    "75\0" "75.png\0" "76\0" "76.png\0"
    "77\0" "77.png\0" "78\0" "78.png\0"
    "7a38712d-0bb0-4d3c-b9af-d54ff86cc9cc\0" "7a38712d-0bb0-4d3c-b9af-d54ff86cc9cc.png\0" "7a38712d-0bb0-4d3c-b9af-d54ff86cc9cc_small\0" "7a38712d-0bb0-4d3c-b9af-d54ff86cc9cc_small.png\0"
    "7a38712d-0bb0-4d3c-b9af-d54ff86cc9cc_smallon\0" "7a38712d-0bb0-4d3c-b9af-d54ff86cc9cc_smallon.png\0" "7b7ff0c6-cc71-498d-8b1e-c029cbb07cf3\0" "7b7ff0c6-cc71-498d-8b1e-c029cbb07cf3.png\0"
    "7b7ff0c6-cc71-498d-8b1e-c029cbb07cf3_small\0" "7b7ff0c6-cc71-498d-8b1e-c029cbb07cf3_small.png\0" "7b7ff0c6-cc71-498d-8b1e-c029cbb07cf3_smallon\0" "7b7ff0c6-cc71-498d-8b1e-c029cbb07cf3_smallon.png\0"
    "8\0" "8.png\0" "80\0" "80.png\0"
    "800\0" "800.png\0" "818ad711-eac5-42e8-80dc-d5ed9f1046f4\0" "818ad711-eac5-42e8-80dc-d5ed9f1046f4.png\0"
    "818ad711-eac5-42e8-80dc-d5ed9f1046f4_small\0" "818ad711-eac5-42e8-80dc-d5ed9f1046f4_small.png\0" "818ad711-eac5-42e8-80dc-d5ed9f1046f4_smallon\0" "818ad711-eac5-42e8-80dc-d5ed9f1046f4_smallon.png\0"
    "818d06a7-7821-4380-8a62-719a9d6b9c9b\0" "818d06a7-7821-4380-8a62-719a9d6b9c9b.png\0" "818d06a7-7821-4380-8a62-719a9d6b9c9b_small\0" "818d06a7-7821-4380-8a62-719a9d6b9c9b_small.png\0"
    "818d06a7-7821-4380-8a62-719a9d6b9c9b_smallon\0" "818d06a7-7821-4380-8a62-719a9d6b9c9b_smallon.png\0" "819abab3-94ad-4798-8b71-bd98c829eb89\0" "819abab3-94ad-4798-8b71-bd98c829eb89.png\0"
    "819abab3-94ad-4798-8b71-bd98c829eb89_small\0" "819abab3-94ad-4798-8b71-bd98c829eb89_small.png\0" "819abab3-94ad-4798-8b71-bd98c829eb89_smallon\0" "819abab3-94ad-4798-8b71-bd98c829eb89_smallon.png\0"
    "83\0" "83.png\0" "835b9806-a8f5-4395-9ae7-a1086d75f5d3\0" "835b9806-a8f5-4395-9ae7-a1086d75f5d3.png\0"
    "835b9806-a8f5-4395-9ae7-a1086d75f5d3_small\0" "835b9806-a8f5-4395-9ae7-a1086d75f5d3_small.png\0" "835b9806-a8f5-4395-9ae7-a1086d75f5d3_smallon\0" "835b9806-a8f5-4395-9ae7-a1086d75f5d3_smallon.png\0"
    "84\0" "84.png\0" "840ad7c6-5295-465f-a6ae-9bc9154b6549\0" "840ad7c6-5295-465f-a6ae-9bc9154b6549.png\0"
    "840ad7c6-5295-465f-a6ae-9bc9154b6549_off\0" "840ad7c6-5295-465f-a6ae-9bc9154b6549_off.png\0" "840ad7c6-5295-465f-a6ae-9bc9154b6549_on\0" "840ad7c6-5295-465f-a6ae-9bc9154b6549_on.png\0"
    "840ad7c6-5295-465f-a6ae-9bc9154b6549_small\0" "840ad7c6-5295-465f-a6ae-9bc9154b6549_small.png\0" "840ad7c6-5295-465f-a6ae-9bc9154b6549_smallon\0" "840ad7c6-5295-465f-a6ae-9bc9154b6549_smallon.png\0"
    "85\0" "85.png\0" "86d46e83-04ea-460a-b3dc-70a0246c7794\0" "86d46e83-04ea-460a-b3dc-70a0246c7794.png\0"
    "86d46e83-04ea-460a-b3dc-70a0246c7794_small\0" "86d46e83-04ea-460a-b3dc-70a0246c7794_small.png\0" "86d46e83-04ea-460a-b3dc-70a0246c7794_smallon\0" "86d46e83-04ea-460a-b3dc-70a0246c7794_smallon.png\0"
    "88\0" "88.png\0" "89\0" "89.png\0"
    "897101b2-567b-11e7-907b-a6006ad3dba0\0" "897101b2-567b-11e7-907b-a6006ad3dba0.png\0" "897101b2-567b-11e7-907b-a6006ad3dba0_small\0" "897101b2-567b-11e7-907b-a6006ad3dba0_small.png\0"
    "897101b2-567b-11e7-907b-a6006ad3dba0_smallon\0" "897101b2-567b-11e7-907b-a6006ad3dba0_smallon.png\0" "8a4cc6cd-16e8-40e4-8c91-2917076f967d\0" "8a4cc6cd-16e8-40e4-8c91-2917076f967d.png\0"
    "8a4cc6cd-16e8-40e4-8c91-2917076f967d_off\0" "8a4cc6cd-16e8-40e4-8c91-2917076f967d_off.png\0" "8a4cc6cd-16e8-40e4-8c91-2917076f967d_on\0" "8a4cc6cd-16e8-40e4-8c91-2917076f967d_on.png\0"
    "8a4cc6cd-16e8-40e4-8c91-2917076f967d_small\0" "8a4cc6cd-16e8-40e4-8c91-2917076f967d_small.png\0" "8a4cc6cd-16e8-40e4-8c91-2917076f967d_smallon\0" "8a4cc6cd-16e8-40e4-8c91-2917076f967d_smallon.png\0"
    "8b271ada-d2ed-477b-bff2-d2450245c3b0\0" "8b271ada-d2ed-477b-bff2-d2450245c3b0.png\0" "8b271ada-d2ed-477b-bff2-d2450245c3b0_small\0" "8b271ada-d2ed-477b-bff2-d2450245c3b0_small.png\0"
    "8b271ada-d2ed-477b-bff2-d2450245c3b0_smallon\0" "8b271ada-d2ed-477b-bff2-d2450245c3b0_smallon.png\0" "8c07fd25-a715-4a64-a4f9-46b0b7a0c1ef\0" "8c07fd25-a715-4a64-a4f9-46b0b7a0c1ef.png\0"
    "8c07fd25-a715-4a64-a4f9-46b0b7a0c1ef_small\0" "8c07fd25-a715-4a64-a4f9-46b0b7a0c1ef_small.png\0" "8c07fd25-a715-4a64-a4f9-46b0b7a0c1ef_smallon\0" "8c07fd25-a715-4a64-a4f9-46b0b7a0c1ef_smallon.png\0"
    "8d8f352a-131e-11e2-8581-b78bf89f9455\0" "8d8f352a-131e-11e2-8581-b78bf89f9455.png\0" "8d8f352a-131e-11e2-8581-b78bf89f9455_small\0" "8d8f352a-131e-11e2-8581-b78bf89f9455_small.png\0"
    "9\0" "9.png\0" "90\0" "90.png\0"
    "900\0" "900.png\0" "91\0" "91.png\0"
    "92\0" "92.png\0" "93\0" "93.png\0"
    "93ce3aba-5fed-4374-adc1-d5cd36dedb36\0" "93ce3aba-5fed-4374-adc1-d5cd36dedb36.png\0" "93ce3aba-5fed-4374-adc1-d5cd36dedb36_small\0" "93ce3aba-5fed-4374-adc1-d5cd36dedb36_small.png\0"
    "93ce3aba-5fed-4374-adc1-d5cd36dedb36_smallon\0" "93ce3aba-5fed-4374-adc1-d5cd36dedb36_smallon.png\0" "94\0" "94.png\0"
    "9532487a-4fbf-4bef-add3-3cde6ee8db16\0" "9532487a-4fbf-4bef-add3-3cde6ee8db16.png\0" "9532487a-4fbf-4bef-add3-3cde6ee8db16_off\0" "9532487a-4fbf-4bef-add3-3cde6ee8db16_off.png\0"
    "9532487a-4fbf-4bef-add3-3cde6ee8db16_on\0" "9532487a-4fbf-4bef-add3-3cde6ee8db16_on.png\0" "9532487a-4fbf-4bef-add3-3cde6ee8db16_small\0" "9532487a-4fbf-4bef-add3-3cde6ee8db16_small.png\0"
    "9532487a-4fbf-4bef-add3-3cde6ee8db16_smallon\0" "9532487a-4fbf-4bef-add3-3cde6ee8db16_smallon.png\0" "96\0" "96.png\0"
    "970c1e6e-9e37-48f1-baf0-eabddb9e989b\0" "970c1e6e-9e37-48f1-baf0-eabddb9e989b.png\0" "970c1e6e-9e37-48f1-baf0-eabddb9e989b_small\0" "970c1e6e-9e37-48f1-baf0-eabddb9e989b_small.png\0"
    "970c1e6e-9e37-48f1-baf0-eabddb9e989b_smallon\0" "970c1e6e-9e37-48f1-baf0-eabddb9e989b_smallon.png\0" "974d2e15-d103-463a-8386-36b9ebd4037f\0" "974d2e15-d103-463a-8386-36b9ebd4037f.png\0"
    "974d2e15-d103-463a-8386-36b9ebd4037f_small\0" "974d2e15-d103-463a-8386-36b9ebd4037f_small.png\0" "974d2e15-d103-463a-8386-36b9ebd4037f_smallon\0" "974d2e15-d103-463a-8386-36b9ebd4037f_smallon.png\0"
    "9927055c-131e-11e2-b78a-63d07f7b7808\0" "9927055c-131e-11e2-b78a-63d07f7b7808.png\0" "9927055c-131e-11e2-b78a-63d07f7b7808_small\0" "9927055c-131e-11e2-b78a-63d07f7b7808_small.png\0"
    "9b0478b4-cb51-4cc8-b58e-682033dfc8ef\0" "9b0478b4-cb51-4cc8-b58e-682033dfc8ef.png\0" "9b0478b4-cb51-4cc8-b58e-682033dfc8ef_small\0" "9b0478b4-cb51-4cc8-b58e-682033dfc8ef_small.png\0"
    "9b0478b4-cb51-4cc8-b58e-682033dfc8ef_smallon\0" "9b0478b4-cb51-4cc8-b58e-682033dfc8ef_smallon.png\0" "9c0b36c2-f503-41fa-b957-4a0bcc7e4d8f\0" "9c0b36c2-f503-41fa-b957-4a0bcc7e4d8f.png\0"
    "9c0b36c2-f503-41fa-b957-4a0bcc7e4d8f_small\0" "9c0b36c2-f503-41fa-b957-4a0bcc7e4d8f_small.png\0" "9c0b36c2-f503-41fa-b957-4a0bcc7e4d8f_smallon\0" "9c0b36c2-f503-41fa-b957-4a0bcc7e4d8f_smallon.png\0"
    "9ccf9a96-b984-4aeb-9227-9b565ff74e06\0" "9ccf9a96-b984-4aeb-9227-9b565ff74e06.png\0" "9ccf9a96-b984-4aeb-9227-9b565ff74e06_off\0" "9ccf9a96-b984-4aeb-9227-9b565ff74e06_off.png\0"
    "9ccf9a96-b984-4aeb-9227-9b565ff74e06_on\0" "9ccf9a96-b984-4aeb-9227-9b565ff74e06_on.png\0" "9ccf9a96-b984-4aeb-9227-9b565ff74e06_small\0" "9ccf9a96-b984-4aeb-9227-9b565ff74e06_small.png\0"
    "9ccf9a96-b984-4aeb-9227-9b565ff74e06_smallon\0" "9ccf9a96-b984-4aeb-9227-9b565ff74e06_smallon.png\0" "9cec604e-b876-4953-88d2-7cd6283d3275\0" "9cec604e-b876-4953-88d2-7cd6283d3275.png\0"
    "9cec604e-b876-4953-88d2-7cd6283d3275_small\0" "9cec604e-b876-4953-88d2-7cd6283d3275_small.png\0" "9cec604e-b876-4953-88d2-7cd6283d3275_smallon\0" "9cec604e-b876-4953-88d2-7cd6283d3275_smallon.png\0"
    "9d24eb35-468b-4148-a6a2-bb764aa9609c\0" "9d24eb35-468b-4148-a6a2-bb764aa9609c.png\0" "9d24eb35-468b-4148-a6a2-bb764aa9609c_small\0" "9d24eb35-468b-4148-a6a2-bb764aa9609c_small.png\0"
    "9d24eb35-468b-4148-a6a2-bb764aa9609c_smallon\0" "9d24eb35-468b-4148-a6a2-bb764aa9609c_smallon.png\0" "9d3ea5d0-9e27-4488-922e-f706c7fa1a8c\0" "9d3ea5d0-9e27-4488-922e-f706c7fa1a8c.png\0"
    "9d3ea5d0-9e27-4488-922e-f706c7fa1a8c_small\0" "9d3ea5d0-9e27-4488-922e-f706c7fa1a8c_small.png\0" "9d3ea5d0-9e27-4488-922e-f706c7fa1a8c_smallon\0" "9d3ea5d0-9e27-4488-922e-f706c7fa1a8c_smallon.png\0"
    "9d6b957c-8a14-4c92-adee-dd0c8fbb2366\0" "9d6b957c-8a14-4c92-adee-dd0c8fbb2366.png\0" "9d6b957c-8a14-4c92-adee-dd0c8fbb2366_off\0" "9d6b957c-8a14-4c92-adee-dd0c8fbb2366_off.png\0"
    "9d6b957c-8a14-4c92-adee-dd0c8fbb2366_on\0" "9d6b957c-8a14-4c92-adee-dd0c8fbb2366_on.png\0" "9d6b957c-8a14-4c92-adee-dd0c8fbb2366_small\0" "9d6b957c-8a14-4c92-adee-dd0c8fbb2366_small.png\0"
    "9d6b957c-8a14-4c92-adee-dd0c8fbb2366_smallon\0" "9d6b957c-8a14-4c92-adee-dd0c8fbb2366_smallon.png\0" "9f67b146-131e-11e2-9510-7f6da0f7f23b\0" "9f67b146-131e-11e2-9510-7f6da0f7f23b.png\0"
    "9f67b146-131e-11e2-9510-7f6da0f7f23b_small\0" "9f67b146-131e-11e2-9510-7f6da0f7f23b_small.png\0" "a1164c5f-1d7a-4b7f-bbec-e9f5acf303b7\0" "a1164c5f-1d7a-4b7f-bbec-e9f5acf303b7.png\0"
    "a1164c5f-1d7a-4b7f-bbec-e9f5acf303b7_small\0" "a1164c5f-1d7a-4b7f-bbec-e9f5acf303b7_small.png\0" "a1164c5f-1d7a-4b7f-bbec-e9f5acf303b7_smallon\0" "a1164c5f-1d7a-4b7f-bbec-e9f5acf303b7_smallon.png\0"
    "a12ff2be-5c15-4e5d-8e51-1f328716ef3d\0" "a12ff2be-5c15-4e5d-8e51-1f328716ef3d.png\0" "a12ff2be-5c15-4e5d-8e51-1f328716ef3d_small\0" "a12ff2be-5c15-4e5d-8e51-1f328716ef3d_small.png\0"
    "a12ff2be-5c15-4e5d-8e51-1f328716ef3d_smallon\0" "a12ff2be-5c15-4e5d-8e51-1f328716ef3d_smallon.png\0" "a181d535-d966-4178-91f9-57278be8d7ea\0" "a181d535-d966-4178-91f9-57278be8d7ea.png\0"
    "a181d535-d966-4178-91f9-57278be8d7ea_off\0" "a181d535-d966-4178-91f9-57278be8d7ea_off.png\0" "a181d535-d966-4178-91f9-57278be8d7ea_on\0" "a181d535-d966-4178-91f9-57278be8d7ea_on.png\0"
    "a181d535-d966-4178-91f9-57278be8d7ea_small\0" "a181d535-d966-4178-91f9-57278be8d7ea_small.png\0" "a181d535-d966-4178-91f9-57278be8d7ea_smallon\0" "a181d535-d966-4178-91f9-57278be8d7ea_smallon.png\0"
    "a3a7fe08-e4dd-4b05-b0a9-945cd717a09b\0" "a3a7fe08-e4dd-4b05-b0a9-945cd717a09b.png\0" "a3a7fe08-e4dd-4b05-b0a9-945cd717a09b_off\0" "a3a7fe08-e4dd-4b05-b0a9-945cd717a09b_off.png\0"
    "a3a7fe08-e4dd-4b05-b0a9-945cd717a09b_on\0" "a3a7fe08-e4dd-4b05-b0a9-945cd717a09b_on.png\0" "a3a7fe08-e4dd-4b05-b0a9-945cd717a09b_small\0" "a3a7fe08-e4dd-4b05-b0a9-945cd717a09b_small.png\0"
    "a3a7fe08-e4dd-4b05-b0a9-945cd717a09b_smallon\0" "a3a7fe08-e4dd-4b05-b0a9-945cd717a09b_smallon.png\0" "a54ab6f8-8fbe-4a90-a43e-2c9993961efd\0" "a54ab6f8-8fbe-4a90-a43e-2c9993961efd.png\0"
    "a54ab6f8-8fbe-4a90-a43e-2c9993961efd_small\0" "a54ab6f8-8fbe-4a90-a43e-2c9993961efd_small.png\0" "a54ab6f8-8fbe-4a90-a43e-2c9993961efd_smallon\0" "a54ab6f8-8fbe-4a90-a43e-2c9993961efd_smallon.png\0"
    "a648ac27-8b04-4cad-a2b2-82a83bcdb741\0" "a648ac27-8b04-4cad-a2b2-82a83bcdb741.png\0" "a648ac27-8b04-4cad-a2b2-82a83bcdb741_small\0" "a648ac27-8b04-4cad-a2b2-82a83bcdb741_small.png\0"
    "a648ac27-8b04-4cad-a2b2-82a83bcdb741_smallon\0" "a648ac27-8b04-4cad-a2b2-82a83bcdb741_smallon.png\0" "ab95c212-7b27-4118-8cd3-0e595ea061d5\0" "ab95c212-7b27-4118-8cd3-0e595ea061d5.png\0"
    "ab95c212-7b27-4118-8cd3-0e595ea061d5_small\0" "ab95c212-7b27-4118-8cd3-0e595ea061d5_small.png\0" "ab95c212-7b27-4118-8cd3-0e595ea061d5_smallon\0" "ab95c212-7b27-4118-8cd3-0e595ea061d5_smallon.png\0"
    "ab969216-131e-11e2-abe8-9710f8cc7eb0\0" "ab969216-131e-11e2-abe8-9710f8cc7eb0.png\0" "ab969216-131e-11e2-abe8-9710f8cc7eb0_small\0" "ab969216-131e-11e2-abe8-9710f8cc7eb0_small.png\0"
    "ac921110-8f9c-40a3-b51c-06f3b1e18c92\0" "ac921110-8f9c-40a3-b51c-06f3b1e18c92.png\0" "ac921110-8f9c-40a3-b51c-06f3b1e18c92_off\0" "ac921110-8f9c-40a3-b51c-06f3b1e18c92_off.png\0"
    "ac921110-8f9c-40a3-b51c-06f3b1e18c92_on\0" "ac921110-8f9c-40a3-b51c-06f3b1e18c92_on.png\0" "ac921110-8f9c-40a3-b51c-06f3b1e18c92_small\0" "ac921110-8f9c-40a3-b51c-06f3b1e18c92_small.png\0"
    "ac921110-8f9c-40a3-b51c-06f3b1e18c92_smallon\0" "ac921110-8f9c-40a3-b51c-06f3b1e18c92_smallon.png\0" "activity\0" "activity.png\0"
    "activitycoach\0" "activitycoach.png\0" "activitygreyline\0" "activitygreyline.png\0"
    "add\0" "add.png\0" "add_circle\0" "add_circle.png\0"
    "add_s\0" "add_s.png\0" "add_swipe\0" "add_swipe.png\0"
    "addphoto_small\0" "addphoto_small.png\0" "album1\0" "album1.png\0"
    "alert\0" "alert.png\0" "alert_big\0" "alert_big.png\0"
    "alert_small\0" "alert_small.png\0" "all\0" "all.png\0"
    "allert_small\0" "allert_small.png\0" "andrew-marr1\0" "andrew-marr1.png\0"
    "apple\0" "apple.png\0" "arrow\0" "arrow.png\0"
    "arrow_off\0" "arrow_off.png\0" "arrow_on\0" "arrow_on.png\0"
    "arrowdown\0" "arrowdown.png\0" "b25a8282-30ce-4ea3-9f92-3e25474b076b\0" "b25a8282-30ce-4ea3-9f92-3e25474b076b.png\0"
    "b25a8282-30ce-4ea3-9f92-3e25474b076b_small\0" "b25a8282-30ce-4ea3-9f92-3e25474b076b_small.png\0" "b25a8282-30ce-4ea3-9f92-3e25474b076b_smallon\0" "b25a8282-30ce-4ea3-9f92-3e25474b076b_smallon.png\0"
    "b2bda41c-131e-11e2-9a42-b76c2c03ce1b\0" "b2bda41c-131e-11e2-9a42-b76c2c03ce1b.png\0" "b2bda41c-131e-11e2-9a42-b76c2c03ce1b_small\0" "b2bda41c-131e-11e2-9a42-b76c2c03ce1b_small.png\0"
    "b4241984-3855-46c7-a940-3604743297bd\0" "b4241984-3855-46c7-a940-3604743297bd.png\0" "b4241984-3855-46c7-a940-3604743297bd_off\0" "b4241984-3855-46c7-a940-3604743297bd_off.png\0"
    "b4241984-3855-46c7-a940-3604743297bd_on\0" "b4241984-3855-46c7-a940-3604743297bd_on.png\0" "b4241984-3855-46c7-a940-3604743297bd_small\0" "b4241984-3855-46c7-a940-3604743297bd_small.png\0"
    "b4241984-3855-46c7-a940-3604743297bd_smallon\0" "b4241984-3855-46c7-a940-3604743297bd_smallon.png\0" "b8bb2074-131e-11e2-ae9f-b3f5f4c18767\0" "b8bb2074-131e-11e2-ae9f-b3f5f4c18767.png\0"
    "b8bb2074-131e-11e2-ae9f-b3f5f4c18767_small\0" "b8bb2074-131e-11e2-ae9f-b3f5f4c18767_small.png\0" "bab09c4a-e61d-4284-b1f3-84135f562217\0" "bab09c4a-e61d-4284-b1f3-84135f562217.png\0"
    "bab09c4a-e61d-4284-b1f3-84135f562217_small\0" "bab09c4a-e61d-4284-b1f3-84135f562217_small.png\0" "bab09c4a-e61d-4284-b1f3-84135f562217_smallon\0" "bab09c4a-e61d-4284-b1f3-84135f562217_smallon.png\0"
    "back\0" "back.png\0" "back_btn\0" "back_btn.png\0"
    "background\0" "background.png\0" "backspace\0" "backspace.png\0"
    "bf4c747e-c437-423e-9801-535e0ea55848\0" "bf4c747e-c437-423e-9801-535e0ea55848.png\0" "bf4c747e-c437-423e-9801-535e0ea55848_small\0" "bf4c747e-c437-423e-9801-535e0ea55848_small.png\0"
    "bf4c747e-c437-423e-9801-535e0ea55848_smallon\0" "bf4c747e-c437-423e-9801-535e0ea55848_smallon.png\0" "bg_check_box\0" "bg_check_box.png\0"
    "bg_selected_box\0" "bg_selected_box.png\0" "bkimage\0" "bkimage.png\0"
    "black_line\0" "black_line.png\0" "blastera\0" "blastera.png\0"
    "blasterb\0" "blasterb.png\0" "blinds_off\0" "blinds_off.png\0"
    "blinds_on\0" "blinds_on.png\0" "bluetooth\0" "bluetooth.png\0"
    "bluetooth_s\0" "bluetooth_s.png\0" "bri\0" "bri.png\0"
    "brightness\0" "brightness.png\0" "britainsgottalent\0" "britainsgottalent.png\0"
    "bulb\0" "bulb.png\0" "bulb_big\0" "bulb_big.png\0"
    "bulb_off\0" "bulb_off.png\0" "bulb_on\0" "bulb_on.png\0"
    "bulb_small\0" "bulb_small.png\0" "buttonbg\0" "buttonbg.png\0"
    "c\0" "c.png\0" "c27fb7a6-131d-11e2-8085-bb50198c538b\0" "c27fb7a6-131d-11e2-8085-bb50198c538b.png\0"
    "c27fb7a6-131d-11e2-8085-bb50198c538b_small\0" "c27fb7a6-131d-11e2-8085-bb50198c538b_small.png\0" "c45b3641-9ce3-43d8-907f-f87838a86c84\0" "c45b3641-9ce3-43d8-907f-f87838a86c84.png\0"
    "c45b3641-9ce3-43d8-907f-f87838a86c84_small\0" "c45b3641-9ce3-43d8-907f-f87838a86c84_small.png\0" "c45b3641-9ce3-43d8-907f-f87838a86c84_smallon\0" "c45b3641-9ce3-43d8-907f-f87838a86c84_smallon.png\0"
    "c4d124b8-f851-4200-86c0-b38494fe6167\0" "c4d124b8-f851-4200-86c0-b38494fe6167.png\0" "c4d124b8-f851-4200-86c0-b38494fe6167_small\0" "c4d124b8-f851-4200-86c0-b38494fe6167_small.png\0"
    "c4d124b8-f851-4200-86c0-b38494fe6167_smallon\0" "c4d124b8-f851-4200-86c0-b38494fe6167_smallon.png\0" "c62c7998-d6bf-4c2d-9e6c-47440e28a113\0" "c62c7998-d6bf-4c2d-9e6c-47440e28a113.png\0"
    "c62c7998-d6bf-4c2d-9e6c-47440e28a113_small\0" "c62c7998-d6bf-4c2d-9e6c-47440e28a113_small.png\0" "c62c7998-d6bf-4c2d-9e6c-47440e28a113_smallon\0" "c62c7998-d6bf-4c2d-9e6c-47440e28a113_smallon.png\0"
    "c6848614-131e-11e2-8672-dbd27517bd91\0" "c6848614-131e-11e2-8672-dbd27517bd91.png\0" "c6848614-131e-11e2-8672-dbd27517bd91_small\0" "c6848614-131e-11e2-8672-dbd27517bd91_small.png\0"
    "c83a52e3-5615-4a0b-987e-58c3d85ffccd\0" "c83a52e3-5615-4a0b-987e-58c3d85ffccd.png\0" "c83a52e3-5615-4a0b-987e-58c3d85ffccd_off\0" "c83a52e3-5615-4a0b-987e-58c3d85ffccd_off.png\0"
    "c83a52e3-5615-4a0b-987e-58c3d85ffccd_on\0" "c83a52e3-5615-4a0b-987e-58c3d85ffccd_on.png\0" "c83a52e3-5615-4a0b-987e-58c3d85ffccd_small\0" "c83a52e3-5615-4a0b-987e-58c3d85ffccd_small.png\0"
    "c83a52e3-5615-4a0b-987e-58c3d85ffccd_smallon\0" "c83a52e3-5615-4a0b-987e-58c3d85ffccd_smallon.png\0" "caprica\0" "caprica.png\0"
    "case_histories\0" "case_histories.png\0" "caution\0" "caution.png\0"
    "cb589261-82db-4113-bc1b-c09ec6e17b2c\0" "cb589261-82db-4113-bc1b-c09ec6e17b2c.png\0" "cb589261-82db-4113-bc1b-c09ec6e17b2c_small\0" "cb589261-82db-4113-bc1b-c09ec6e17b2c_small.png\0"
    "cb589261-82db-4113-bc1b-c09ec6e17b2c_smallon\0" "cb589261-82db-4113-bc1b-c09ec6e17b2c_smallon.png\0" "cd\0" "cd.png\0"
    "cd4e7be4-131e-11e2-888a-df753ee9c6df\0" "cd4e7be4-131e-11e2-888a-df753ee9c6df.png\0" "cd4e7be4-131e-11e2-888a-df753ee9c6df_small\0" "cd4e7be4-131e-11e2-888a-df753ee9c6df_small.png\0"
    "cd78e011-e7fd-42ea-b6d8-fafca64b9c09\0" "cd78e011-e7fd-42ea-b6d8-fafca64b9c09.png\0" "cd78e011-e7fd-42ea-b6d8-fafca64b9c09_small\0" "cd78e011-e7fd-42ea-b6d8-fafca64b9c09_small.png\0"
    "cd78e011-e7fd-42ea-b6d8-fafca64b9c09_smallon\0" "cd78e011-e7fd-42ea-b6d8-fafca64b9c09_smallon.png\0" "ceda3f57-1d34-48f0-852d-ec9c425b2733\0" "ceda3f57-1d34-48f0-852d-ec9c425b2733.png\0"
    "ceda3f57-1d34-48f0-852d-ec9c425b2733_small\0" "ceda3f57-1d34-48f0-852d-ec9c425b2733_small.png\0" "ceda3f57-1d34-48f0-852d-ec9c425b2733_smallon\0" "ceda3f57-1d34-48f0-852d-ec9c425b2733_smallon.png\0"
    "cedd3f0f-932a-4135-8f2d-1670550f20ee\0" "cedd3f0f-932a-4135-8f2d-1670550f20ee.png\0" "cedd3f0f-932a-4135-8f2d-1670550f20ee_small\0" "cedd3f0f-932a-4135-8f2d-1670550f20ee_small.png\0"
    "cedd3f0f-932a-4135-8f2d-1670550f20ee_smallon\0" "cedd3f0f-932a-4135-8f2d-1670550f20ee_smallon.png\0" "cfa819f4-db13-4f04-985d-d59087108d62\0" "cfa819f4-db13-4f04-985d-d59087108d62.png\0"
    "cfa819f4-db13-4f04-985d-d59087108d62_small\0" "cfa819f4-db13-4f04-985d-d59087108d62_small.png\0" "cfa819f4-db13-4f04-985d-d59087108d62_smallon\0" "cfa819f4-db13-4f04-985d-d59087108d62_smallon.png\0"
    "charged\0" "charged.png\0" "charging\0" "charging.png\0"
    "chargingcradle\0" "chargingcradle.png\0" "checkbox\0" "checkbox.png\0"
    "checkbox_true\0" "checkbox_true.png\0" "checkmark\0" "checkmark.png\0"
    "chevron\0" "chevron.png\0" "chevron_white\0" "chevron_white.png\0"
    "clock_big\0" "clock_big.png\0" "clock_green\0" "clock_green.png\0"
    "clock_small\0" "clock_small.png\0" "close\0" "close.png\0"
    "collapse\0" "collapse.png\0" "color\0" "color.png\0"
    "color1\0" "color1.png\0" "color2\0" "color2.png\0"
    "color3\0" "color3.png\0" "color4\0" "color4.png\0"
    "color5\0" "color5.png\0" "commands_preview\0" "commands_preview.png\0"
    "computer\0" "computer.png\0" "connecthub\0" "connecthub.png\0"
    "connecting_firetv\0" "connecting_firetv.png\0" "connecting_nexusplayer\0" "connecting_nexusplayer.png\0"
    "connecting_ps3\0" "connecting_ps3.png\0" "connecting_ps4\0" "connecting_ps4.png\0"
    "connecting_wii\0" "connecting_wii.png\0" "connecting_wiiu\0" "connecting_wiiu.png\0"
    "covering_off\0" "covering_off.png\0" "covering_on\0" "covering_on.png\0"
    "cradle\0" "cradle.png\0" "cradledownload\0" "cradledownload.png\0"
    "cradlesetup\0" "cradlesetup.png\0" "cricket_the_ashes\0" "cricket_the_ashes.png\0"
    "cross\0" "cross.png\0" "ct\0" "ct.png\0"
    "d1d5e928-d0ad-488a-a43e-56fd6d17209b\0" "d1d5e928-d0ad-488a-a43e-56fd6d17209b.png\0" "d1d5e928-d0ad-488a-a43e-56fd6d17209b_small\0" "d1d5e928-d0ad-488a-a43e-56fd6d17209b_small.png\0"
    "d1d5e928-d0ad-488a-a43e-56fd6d17209b_smallon\0" "d1d5e928-d0ad-488a-a43e-56fd6d17209b_smallon.png\0" "d22a587c-e45c-4b4a-9396-19396eb8e32b\0" "d22a587c-e45c-4b4a-9396-19396eb8e32b.png\0"
    "d22a587c-e45c-4b4a-9396-19396eb8e32b_small\0" "d22a587c-e45c-4b4a-9396-19396eb8e32b_small.png\0" "d22a587c-e45c-4b4a-9396-19396eb8e32b_smallon\0" "d22a587c-e45c-4b4a-9396-19396eb8e32b_smallon.png\0"
    "d4f91d44-f634-41fb-a9be-fc8f63abced2\0" "d4f91d44-f634-41fb-a9be-fc8f63abced2.png\0" "d4f91d44-f634-41fb-a9be-fc8f63abced2_small\0" "d4f91d44-f634-41fb-a9be-fc8f63abced2_small.png\0"
    "d4f91d44-f634-41fb-a9be-fc8f63abced2_smallon\0" "d4f91d44-f634-41fb-a9be-fc8f63abced2_smallon.png\0" "d636fd4e-016c-447f-ba4a-25e8943e23f4\0" "d636fd4e-016c-447f-ba4a-25e8943e23f4.png\0"
    "d636fd4e-016c-447f-ba4a-25e8943e23f4_small\0" "d636fd4e-016c-447f-ba4a-25e8943e23f4_small.png\0" "d636fd4e-016c-447f-ba4a-25e8943e23f4_smallon\0" "d636fd4e-016c-447f-ba4a-25e8943e23f4_smallon.png\0"
    "d70209ce-a536-4194-84d5-1648087bb060\0" "d70209ce-a536-4194-84d5-1648087bb060.png\0" "d70209ce-a536-4194-84d5-1648087bb060_small\0" "d70209ce-a536-4194-84d5-1648087bb060_small.png\0"
    "d70209ce-a536-4194-84d5-1648087bb060_smallon\0" "d70209ce-a536-4194-84d5-1648087bb060_smallon.png\0" "d7f21109-8f71-4edb-990a-bcab435efb92\0" "d7f21109-8f71-4edb-990a-bcab435efb92.png\0"
    "d7f21109-8f71-4edb-990a-bcab435efb92_off\0" "d7f21109-8f71-4edb-990a-bcab435efb92_off.png\0" "d7f21109-8f71-4edb-990a-bcab435efb92_on\0" "d7f21109-8f71-4edb-990a-bcab435efb92_on.png\0"
    "d7f21109-8f71-4edb-990a-bcab435efb92_small\0" "d7f21109-8f71-4edb-990a-bcab435efb92_small.png\0" "d7f21109-8f71-4edb-990a-bcab435efb92_smallon\0" "d7f21109-8f71-4edb-990a-bcab435efb92_smallon.png\0"
    "dec07396-b858-47e8-ae50-4ab346af1d98\0" "dec07396-b858-47e8-ae50-4ab346af1d98.png\0" "dec07396-b858-47e8-ae50-4ab346af1d98_small\0" "dec07396-b858-47e8-ae50-4ab346af1d98_small.png\0"
    "dec07396-b858-47e8-ae50-4ab346af1d98_smallon\0" "dec07396-b858-47e8-ae50-4ab346af1d98_smallon.png\0" "default\0" "default.png\0"
    "device_bg\0" "device_bg.png\0" "device_blaster\0" "device_blaster.png\0"
    "device_group2\0" "device_group2.png\0" "device_group3\0" "device_group3.png\0"
    "device_group4\0" "device_group4.png\0" "devicecoach\0" "devicecoach.png\0"
    "devicelock_lock\0" "devicelock_lock.png\0" "devicelock_unlock\0" "devicelock_unlock.png\0"
    "devices\0" "devices.png\0" "dff3a4b7-b2a5-41f6-8347-77cac20a7dd0\0" "dff3a4b7-b2a5-41f6-8347-77cac20a7dd0.png\0"
    "dff3a4b7-b2a5-41f6-8347-77cac20a7dd0_small\0" "dff3a4b7-b2a5-41f6-8347-77cac20a7dd0_small.png\0" "dff3a4b7-b2a5-41f6-8347-77cac20a7dd0_smallon\0" "dff3a4b7-b2a5-41f6-8347-77cac20a7dd0_smallon.png\0"
    "div_line\0" "div_line.png\0" "divline\0" "divline.png\0"
    "divline_02\0" "divline_02.png\0" "doorlock_lock\0" "doorlock_lock.png\0"
    "doorlock_unlock\0" "doorlock_unlock.png\0" "downarrow\0" "downarrow.png\0"
    "download_icon\0" "download_icon.png\0" "drwho\0" "drwho.png\0"
    "dvd\0" "dvd.png\0" "e\0" "e.png\0"
    "e816d949-6f22-4fa2-a278-17fabe2cfcc9\0" "e816d949-6f22-4fa2-a278-17fabe2cfcc9.png\0" "e816d949-6f22-4fa2-a278-17fabe2cfcc9_small\0" "e816d949-6f22-4fa2-a278-17fabe2cfcc9_small.png\0"
    "e816d949-6f22-4fa2-a278-17fabe2cfcc9_smallon\0" "e816d949-6f22-4fa2-a278-17fabe2cfcc9_smallon.png\0" "e942edfa-826d-4b06-9e8f-073f8895e69c\0" "e942edfa-826d-4b06-9e8f-073f8895e69c.png\0"
    "e942edfa-826d-4b06-9e8f-073f8895e69c_small\0" "e942edfa-826d-4b06-9e8f-073f8895e69c_small.png\0" "e942edfa-826d-4b06-9e8f-073f8895e69c_smallon\0" "e942edfa-826d-4b06-9e8f-073f8895e69c_smallon.png\0"
    "eac61c29-abb4-4545-9f69-85010b4ccad5\0" "eac61c29-abb4-4545-9f69-85010b4ccad5.png\0" "eac61c29-abb4-4545-9f69-85010b4ccad5_off\0" "eac61c29-abb4-4545-9f69-85010b4ccad5_off.png\0"
    "eac61c29-abb4-4545-9f69-85010b4ccad5_on\0" "eac61c29-abb4-4545-9f69-85010b4ccad5_on.png\0" "eac61c29-abb4-4545-9f69-85010b4ccad5_small\0" "eac61c29-abb4-4545-9f69-85010b4ccad5_small.png\0"
    "eac61c29-abb4-4545-9f69-85010b4ccad5_smallon\0" "eac61c29-abb4-4545-9f69-85010b4ccad5_smallon.png\0" "eb6113e5-431d-4642-9348-f1fd23207b69\0" "eb6113e5-431d-4642-9348-f1fd23207b69.png\0"
    "eb6113e5-431d-4642-9348-f1fd23207b69_small\0" "eb6113e5-431d-4642-9348-f1fd23207b69_small.png\0" "eb6113e5-431d-4642-9348-f1fd23207b69_smallon\0" "eb6113e5-431d-4642-9348-f1fd23207b69_smallon.png\0"
    "ec6648b8-49ee-4457-95e4-f31b242d989a\0" "ec6648b8-49ee-4457-95e4-f31b242d989a.png\0" "ec6648b8-49ee-4457-95e4-f31b242d989a_off\0" "ec6648b8-49ee-4457-95e4-f31b242d989a_off.png\0"
    "ec6648b8-49ee-4457-95e4-f31b242d989a_on\0" "ec6648b8-49ee-4457-95e4-f31b242d989a_on.png\0" "ec6648b8-49ee-4457-95e4-f31b242d989a_small\0" "ec6648b8-49ee-4457-95e4-f31b242d989a_small.png\0"
    "ec6648b8-49ee-4457-95e4-f31b242d989a_smallon\0" "ec6648b8-49ee-4457-95e4-f31b242d989a_smallon.png\0" "edcd349e-0bb5-4320-a1ae-d409bcfba325\0" "edcd349e-0bb5-4320-a1ae-d409bcfba325.png\0"
    "edcd349e-0bb5-4320-a1ae-d409bcfba325_small\0" "edcd349e-0bb5-4320-a1ae-d409bcfba325_small.png\0" "edcd349e-0bb5-4320-a1ae-d409bcfba325_smallon\0" "edcd349e-0bb5-4320-a1ae-d409bcfba325_smallon.png\0"
    "edit\0" "edit.png\0" "edit_lock\0" "edit_lock.png\0"
    "efd06b84-dce8-4bf7-af0c-afac990862b5\0" "efd06b84-dce8-4bf7-af0c-afac990862b5.png\0" "efd06b84-dce8-4bf7-af0c-afac990862b5_small\0" "efd06b84-dce8-4bf7-af0c-afac990862b5_small.png\0"
    "efd06b84-dce8-4bf7-af0c-afac990862b5_smallon\0" "efd06b84-dce8-4bf7-af0c-afac990862b5_smallon.png\0" "expand\0" "expand.png\0"
    "f30d50e9-96a2-4a44-92d5-9a42431f83da\0" "f30d50e9-96a2-4a44-92d5-9a42431f83da.png\0" "f30d50e9-96a2-4a44-92d5-9a42431f83da_off\0" "f30d50e9-96a2-4a44-92d5-9a42431f83da_off.png\0"
    "f30d50e9-96a2-4a44-92d5-9a42431f83da_on\0" "f30d50e9-96a2-4a44-92d5-9a42431f83da_on.png\0" "f30d50e9-96a2-4a44-92d5-9a42431f83da_small\0" "f30d50e9-96a2-4a44-92d5-9a42431f83da_small.png\0"
    "f30d50e9-96a2-4a44-92d5-9a42431f83da_smallon\0" "f30d50e9-96a2-4a44-92d5-9a42431f83da_smallon.png\0" "fa224ad1-a6b0-4fb3-84a1-9ee204c0dcd9\0" "fa224ad1-a6b0-4fb3-84a1-9ee204c0dcd9.png\0"
    "fa224ad1-a6b0-4fb3-84a1-9ee204c0dcd9_small\0" "fa224ad1-a6b0-4fb3-84a1-9ee204c0dcd9_small.png\0" "fa224ad1-a6b0-4fb3-84a1-9ee204c0dcd9_smallon\0" "fa224ad1-a6b0-4fb3-84a1-9ee204c0dcd9_smallon.png\0"
    "fad05710-2621-4042-9dd4-b3466665a584\0" "fad05710-2621-4042-9dd4-b3466665a584.png\0" "fad05710-2621-4042-9dd4-b3466665a584_off\0" "fad05710-2621-4042-9dd4-b3466665a584_off.png\0"
    "fad05710-2621-4042-9dd4-b3466665a584_on\0" "fad05710-2621-4042-9dd4-b3466665a584_on.png\0" "fad05710-2621-4042-9dd4-b3466665a584_small\0" "fad05710-2621-4042-9dd4-b3466665a584_small.png\0"
    "fad05710-2621-4042-9dd4-b3466665a584_smallon\0" "fad05710-2621-4042-9dd4-b3466665a584_smallon.png\0" "favlineh\0" "favlineh.png\0"
    "favlinetop\0" "favlinetop.png\0" "favlinev\0" "favlinev.png\0"
    "favorites_preview\0" "favorites_preview.png\0" "favremove\0" "favremove.png\0"
    "favrokuline\0" "favrokuline.png\0" "fcf344ce-4029-406c-8e11-582d7a7bfb08\0" "fcf344ce-4029-406c-8e11-582d7a7bfb08.png\0"
    "fcf344ce-4029-406c-8e11-582d7a7bfb08_small\0" "fcf344ce-4029-406c-8e11-582d7a7bfb08_small.png\0" "fcf344ce-4029-406c-8e11-582d7a7bfb08_smallon\0" "fcf344ce-4029-406c-8e11-582d7a7bfb08_smallon.png\0"
    "fdc89d40-dbbf-469b-9fc9-b24a6651fe6a\0" "fdc89d40-dbbf-469b-9fc9-b24a6651fe6a.png\0" "fdc89d40-dbbf-469b-9fc9-b24a6651fe6a_small\0" "fdc89d40-dbbf-469b-9fc9-b24a6651fe6a_small.png\0"
    "fdc89d40-dbbf-469b-9fc9-b24a6651fe6a_smallon\0" "fdc89d40-dbbf-469b-9fc9-b24a6651fe6a_smallon.png\0" "firetv\0" "firetv.png\0"
    "firmwareupdate\0" "firmwareupdate.png\0" "firmwareupdated\0" "firmwareupdated.png\0"
    "flip\0" "flip.png\0" "flip_device\0" "flip_device.png\0"
    "footermenu\0" "footermenu.png\0" "footermenu_sleeptimer\0" "footermenu_sleeptimer.png\0"
    "forward\0" "forward.png\0" "fwupdate\0" "fwupdate.png\0"
    "game\0" "game.png\0" "game_of_thrones\0" "game_of_thrones.png\0"
    "generic\0" "generic.png\0" "gesture_arrow\0" "gesture_arrow.png\0"
    "gesture_bg\0" "gesture_bg.png\0" "gesture_box\0" "gesture_box.png\0"
    "gesture_cue\0" "gesture_cue.png\0" "gesture_preview\0" "gesture_preview.png\0"
    "gesture_pulldown\0" "gesture_pulldown.png\0" "gesturehand\0" "gesturehand.png\0"
    "glee\0" "glee.png\0" "grow-your-own\0" "grow-your-own.png\0"
    "hatemp_bg\0" "hatemp_bg.png\0" "help\0" "help.png\0"
    "help2\0" "help2.png\0" "helpdefaulttv\0" "helpdefaulttv.png\0"
    "heos\0" "heos.png\0" "hint\0" "hint.png\0"
    "hold\0" "hold.png\0" "home\0" "home.png\0"
    "hopsactivitycoach\0" "hopsactivitycoach.png\0" "hopscharging\0" "hopscharging.png\0"
    "hopscommands_preview\0" "hopscommands_preview.png\0" "hopsdevice_blaster\0" "hopsdevice_blaster.png\0"
    "hopsdevice_group2\0" "hopsdevice_group2.png\0" "hopsdevice_group3\0" "hopsdevice_group3.png\0"
    "hopsdevice_group4\0" "hopsdevice_group4.png\0" "hopsdevicecoach\0" "hopsdevicecoach.png\0"
    "hopsfavorites_preview\0" "hopsfavorites_preview.png\0" "hopsgesture_box\0" "hopsgesture_box.png\0"
    "hopsgesture_preview\0" "hopsgesture_preview.png\0" "hopslevel10\0" "hopslevel10.png\0"
    "hopslevel100\0" "hopslevel100.png\0" "hopslevel20\0" "hopslevel20.png\0"
    "hopslevel30\0" "hopslevel30.png\0" "hopslevel40\0" "hopslevel40.png\0"
    "hopslevel50\0" "hopslevel50.png\0" "hopslevel60\0" "hopslevel60.png\0"
    "hopslevel70\0" "hopslevel70.png\0" "hopslevel80\0" "hopslevel80.png\0"
    "hopslevel90\0" "hopslevel90.png\0" "hopslooking_for_hub\0" "hopslooking_for_hub.png\0"
    "hopsmenu\0" "hopsmenu.png\0" "hopsmenu_sleeptimer\0" "hopsmenu_sleeptimer.png\0"
    "hopspower_icon\0" "hopspower_icon.png\0" "hopsremote_paired\0" "hopsremote_paired.png\0"
    "hopsrflinklost\0" "hopsrflinklost.png\0" "hopssavetohub\0" "hopssavetohub.png\0"
    "hopsswipe_1\0" "hopsswipe_1.png\0" "hopsswipe_10\0" "hopsswipe_10.png\0"
    "hopsswipe_11\0" "hopsswipe_11.png\0" "hopsswipe_2\0" "hopsswipe_2.png\0"
    "hopsswipe_3\0" "hopsswipe_3.png\0" "hopsswipe_4\0" "hopsswipe_4.png\0"
    "hopsswipe_5\0" "hopsswipe_5.png\0" "hopsswipe_6\0" "hopsswipe_6.png\0"
    "hopsswipe_7\0" "hopsswipe_7.png\0" "hopsswipe_8\0" "hopsswipe_8.png\0"
    "hopsswipe_9\0" "hopsswipe_9.png\0" "hub\0" "hub.png\0"
    "hue_concentrate\0" "hue_concentrate.png\0" "hue_energize\0" "hue_energize.png\0"
    "hue_reading\0" "hue_reading.png\0" "hue_relax\0" "hue_relax.png\0"
    "hunterdouglas_0\0" "hunterdouglas_0.png\0" "hunterdouglas_1\0" "hunterdouglas_1.png\0"
    "hunterdouglas_10\0" "hunterdouglas_10.png\0" "hunterdouglas_11\0" "hunterdouglas_11.png\0"
    "hunterdouglas_12\0" "hunterdouglas_12.png\0" "hunterdouglas_13\0" "hunterdouglas_13.png\0"
    "hunterdouglas_14\0" "hunterdouglas_14.png\0" "hunterdouglas_15\0" "hunterdouglas_15.png\0"
    "hunterdouglas_2\0" "hunterdouglas_2.png\0" "hunterdouglas_3\0" "hunterdouglas_3.png\0"
    "hunterdouglas_4\0" "hunterdouglas_4.png\0" "hunterdouglas_5\0" "hunterdouglas_5.png\0"
    "hunterdouglas_6\0" "hunterdouglas_6.png\0" "hunterdouglas_7\0" "hunterdouglas_7.png\0"
    "hunterdouglas_8\0" "hunterdouglas_8.png\0" "hunterdouglas_9\0" "hunterdouglas_9.png\0"
    "in_treatment\0" "in_treatment.png\0" "injustice\0" "injustice.png\0"
    "international_football\0" "international_football.png\0" "ir\0" "ir.png\0"
    "justified\0" "justified.png\0" "keypad\0" "keypad.png\0"
    "lamp\0" "lamp.png\0" "lamp_off\0" "lamp_off.png\0"
    "lamp_on\0" "lamp_on.png\0" "leadballoon\0" "leadballoon.png\0"
    "left_arrow\0" "left_arrow.png\0" "less\0" "less.png\0"
    "level100\0" "level100.png\0" "level25\0" "level25.png\0"
    "level50\0" "level50.png\0" "light\0" "light.png\0"
    "light1\0" "light1.png\0" "light2\0" "light2.png\0"
    "lock\0" "lock-icon\0" "lock-icon.png\0" "lock.png\0"
    "lock_lock\0" "lock_lock.png\0" "lock_unlock\0" "lock_unlock.png\0"
    "lockscreen\0" "lockscreen.png\0" "looking_for_hub\0" "looking_for_hub.png\0"
    "low-battery\0" "low-battery.png\0" "lowbattery\0" "lowbattery.png\0"
    "menu\0" "menu-bg\0" "menu-bg.png\0" "menu.png\0"
    "menu_sleeptimer\0" "menu_sleeptimer.png\0" "menubg\0" "menubg.png\0"
    "microusb\0" "microusb.png\0" "minisystem\0" "minisystem.png\0"
    "minus\0" "minus.png\0" "minus_hover\0" "minus_hover.png\0"
    "minus_normal\0" "minus_normal.png\0" "modern-family\0" "modern-family.png\0"
    "more\0" "more.png\0" "movie\0" "movie.png\0"
    "music\0" "music.png\0" "mute\0" "mute.png\0"
    "myharmony\0" "myharmony.png\0" "myharmonyblocking\0" "myharmonyblocking.png\0"
    "myharmonydismiss\0" "myharmonydismiss.png\0" "ncis\0" "ncis.png\0"
    "nest_away\0" "nest_away.png\0" "nestprotect_off\0" "nestprotect_off.png\0"
    "nestprotect_on\0" "nestprotect_on.png\0" "nexusplayer_pairing\0" "nexusplayer_pairing.png\0"
    "nofavoriteconfig\0" "nofavoriteconfig.png\0" "nofavorites\0" "nofavorites.png\0"
    "number\0" "number.png\0" "numpad\0" "numpad.png\0"
    "numpad_outline\0" "numpad_outline.png\0" "numpad_preview\0" "numpad_preview.png\0"
    "off_bg\0" "off_bg.png\0" "ok\0" "ok.png\0"
    "oldsync\0" "oldsync.png\0" "on_bg\0" "on_bg.png\0"
    "onoff_drag\0" "onoff_drag.png\0" "oob_img\0" "oob_img.png\0"
    "oobapp\0" "oobapp.png\0" "outlaw\0" "outlaw.png\0"
    "pause\0" "pause.png\0" "pc\0" "pc.png\0"
    "pc_hops\0" "pc_hops.png\0" "pc_remote\0" "pc_remote.png\0"
    "pc_wifi_hops\0" "pc_wifi_hops.png\0" "pc_wifi_remote\0" "pc_wifi_remote.png\0"
    "play\0" "play.png\0" "playgame\0" "playgame.png\0"
    "playpause\0" "playpause.png\0" "plug1\0" "plug1.png\0"
    "plug2\0" "plug2.png\0" "plug_off\0" "plug_off.png\0"
    "plug_on\0" "plug_on.png\0" "pluggroup_off\0" "pluggroup_off.png\0"
    "pluggroup_on\0" "pluggroup_on.png\0" "plus\0" "plus.png\0"
    "plus_hover\0" "plus_hover.png\0" "plus_normal\0" "plus_normal.png\0"
    "poor_kids\0" "poor_kids.png\0" "popstar-to-operastar\0" "popstar-to-operastar.png\0"
    "power\0" "power.png\0" "power_icon\0" "power_icon.png\0"
    "power_off\0" "power_off.png\0" "power_on\0" "power_on.png\0"
    "poweroff\0" "poweroff.png\0" "presence_off\0" "presence_off.png\0"
    "presence_on\0" "presence_on.png\0" "projector\0" "projector.png\0"
    "ps\0" "ps.png\0" "ps3\0" "ps3.png\0"
    "ps4\0" "ps4.png\0" "psychoville\0" "psychoville.png\0"
    "pull_down\0" "pull_down.png\0" "pull_up\0" "pull_up.png\0"
    "pulldown_arrow\0" "pulldown_arrow.png\0" "pullup_arrow\0" "pullup_arrow.png\0"
    "pvr\0" "pvr.png\0" "rambo\0" "rambo.png\0"
    "receiver\0" "receiver.png\0" "record\0" "record.png\0"
    "red\0" "red.png\0" "remote_paired\0" "remote_paired.png\0"
    "remove\0" "remove.png\0" "reorder\0" "reorder.png\0"
    "reorder_old\0" "reorder_old.png\0" "rewind\0" "rewind.png\0"
    "rflinklost\0" "rflinklost.png\0" "right_arrow\0" "right_arrow.png\0"
    "roku\0" "roku.png\0" "role_models\0" "role_models.png\0"
    "rubicon\0" "rubicon.png\0" "satellite\0" "satellite.png\0"
    "savetohub\0" "savetohub.png\0" "saving_private_ryan\0" "saving_private_ryan.png\0"
    "scene-default_hops\0" "scene-default_hops.png\0" "scene-default_jrf\0" "scene-default_jrf.png\0"
    "scene_icon\0" "scene_icon.png\0" "scott_n_bailey\0" "scott_n_bailey.png\0"
    "sensor_off\0" "sensor_off.png\0" "sensor_on\0" "sensor_on.png\0"
    "separator\0" "separator.png\0" "sequence\0" "sequence.png\0"
    "settings\0" "settings.png\0" "shield\0" "shield.png\0"
    "slidelock\0" "slidelock.png\0" "slideunlock\0" "slideunlock.png\0"
    "smarttv\0" "smarttv.png\0" "sonos\0" "sonos.png\0"
    "stargate_universe\0" "stargate_universe.png\0" "step1\0" "step1.png\0"
    "step2\0" "step2.png\0" "step3\0" "step3.png\0"
    "stop\0" "stop.png\0" "swipe_1\0" "swipe_1.png\0"
    "swipe_10\0" "swipe_10.png\0" "swipe_11\0" "swipe_11.png\0"
    "swipe_2\0" "swipe_2.png\0" "swipe_3\0" "swipe_3.png\0"
    "swipe_4\0" "swipe_4.png\0" "swipe_5\0" "swipe_5.png\0"
    "swipe_6\0" "swipe_6.png\0" "swipe_7\0" "swipe_7.png\0"
    "swipe_8\0" "swipe_8.png\0" "swipe_9\0" "swipe_9.png\0"
    "switch\0" "switch.png\0" "sync\0" "sync.png\0"
    "text_btn_hover\0" "text_btn_hover.png\0" "the-cleverest_child_n_me\0" "the-cleverest_child_n_me.png\0"
    "the-fairy\0" "the-fairy.png\0" "the_apprentice\0" "the_apprentice.png\0"
    "the_mentalist\0" "the_mentalist.png\0" "the_shadow_line\0" "the_shadow_line.png\0"
    "thermostat_big\0" "thermostat_big.png\0" "thermostat_off\0" "thermostat_off.png\0"
    "thermostat_on\0" "thermostat_on.png\0" "theroyal\0" "theroyal.png\0"
    "tick\0" "tick.png\0" "timeout\0" "timeout.png\0"
    "tips\0" "tips.png\0" "toolbarbg\0" "toolbarbg.png\0"
    "toolbarbgwithblackline\0" "toolbarbgwithblackline.png\0" "toolbarblackline\0" "toolbarblackline.png\0"
    "tv\0" "tv.png\0" "tvcam\0" "tvcam.png\0"
    "unable_to_pair\0" "unable_to_pair.png\0" "uparrow\0" "uparrow.png\0"
    "updatingfirmware\0" "updatingfirmware.png\0" "usb\0" "usb.png\0"
    "volume\0" "volume.png\0" "wall-adapter\0" "wall-adapter.png\0"
    "watchtv\0" "watchtv.png\0" "waterheater_off\0" "waterheater_off.png\0"
    "white_line\0" "white_line.png\0" "wii\0" "wii.png\0"
    "wii_bg\0" "wii_bg.png\0" "wii_cursor\0" "wii_cursor.png\0"
    "wiihome\0" "wiihome.png\0" "wiiu\0" "wiiu.png\0"
    "wrong\0" "wrong.png\0" "x-men_the_last_stand\0" "x-men_the_last_stand.png\0"
    "xbox\0" "xbox.png\0" "zoom\0" "zoom.png\0";

static const icon_lookup_t s_icon_lookup[] = {
    {0, 1}, {2, 1}, {8, 2}, {45, 2}, {86, 3}, {129, 3},
    {176, 4}, {221, 4}, {270, 5}, {307, 5}, {348, 6}, {391, 6},
    {438, 7}, {483, 7}, {532, 8}, {569, 8}, {610, 9}, {653, 9},
    {700, 10}, {745, 10}, {794, 11}, {831, 11}, {872, 12}, {915, 12},
    {962, 13}, {1007, 13}, {1056, 14}, {1093, 14}, {1134, 15}, {1177, 15},
    {1224, 16}, {1269, 16}, {1318, 17}, {1355, 17}, {1396, 18}, {1439, 18},
    {1486, 19}, {1531, 19}, {1580, 20}, {1617, 20}, {1658, 21}, {1701, 21},
    {1748, 22}, {1793, 22}, {1842, 23}, {1879, 23}, {1920, 24}, {1963, 24},
    {2010, 25}, {2055, 25}, {2104, 26}, {2106, 26}, {2112, 27}, {2115, 27},
    {2122, 28}, {2126, 28}, {2134, 29}, {2138, 29}, {2146, 30}, {2150, 30},
    {2158, 31}, {2162, 31}, {2170, 32}, {2174, 32}, {2182, 33}, {2186, 33},
    {2194, 34}, {2198, 34}, {2206, 35}, {2210, 35}, {2218, 36}, {2222, 36},
    {2230, 37}, {2234, 37}, {2242, 38}, {2246, 38}, {2254, 39}, {2258, 39},
    {2266, 40}, {2270, 40}, {2278, 41}, {2282, 41}, {2290, 42}, {2294, 42},
    {2302, 43}, {2306, 43}, {2314, 44}, {2318, 44}, {2326, 45}, {2330, 45},
    {2338, 46}, {2342, 46}, {2350, 47}, {2354, 47}, {2362, 48}, {2366, 48},
    {2374, 49}, {2378, 49}, {2386, 50}, {2390, 50}, {2398, 51}, {2402, 51},
    {2410, 52}, {2413, 52}, {2420, 53}, {2424, 53}, {2432, 54}, {2436, 54},
    {2444, 55}, {2448, 55}, {2456, 56}, {2460, 56}, {2468, 57}, {2472, 57},
    {2480, 58}, {2484, 58}, {2492, 59}, {2496, 59}, {2504, 60}, {2508, 60},
    {2516, 61}, {2520, 61}, {2528, 62}, {2532, 62}, {2540, 63}, {2544, 63},
    {2552, 64}, {2556, 64}, {2564, 65}, {2567, 65}, {2574, 66}, {2578, 66},
    {2586, 67}, {2590, 67}, {2598, 68}, {2602, 68}, {2610, 69}, {2614, 69},
    {2622, 70}, {2626, 70}, {2634, 71}, {2638, 71}, {2646, 72}, {2650, 72},
    {2658, 73}, {2662, 73}, {2670, 74}, {2707, 74}, {2748, 75}, {2791, 75},
    {2838, 76}, {2883, 76}, {2932, 77}, {2936, 77}, {2944, 78}, {2948, 78},
    {2956, 79}, {2960, 79}, {2968, 80}, {2972, 80}, {2980, 81}, {3017, 81},
    {3058, 82}, {3101, 82}, {3148, 83}, {3193, 83}, {3242, 84}, {3244, 84},
    {3250, 85}, {3254, 85}, {3262, 86}, {3266, 86}, {3274, 87}, {3278, 87},
    {3286, 88}, {3290, 88}, {3298, 89}, {3335, 89}, {3376, 90}, {3419, 90},
    {3466, 91}, {3511, 91}, {3560, 92}, {3564, 92}, {3572, 93}, {3576, 93},
    {3584, 94}, {3588, 94}, {3596, 95}, {3600, 95}, {3608, 96}, {3612, 96},
    {3620, 97}, {3657, 97}, {3698, 98}, {3741, 98}, {3788, 99}, {3833, 99},
    {3882, 100}, {3886, 100}, {3894, 101}, {3898, 101}, {3906, 102}, {3910, 102},
    {3918, 103}, {3922, 103}, {3930, 104}, {3934, 104}, {3942, 105}, {3946, 105},
    {3954, 106}, {3958, 106}, {3966, 107}, {3970, 107}, {3978, 108}, {3982, 108},
    {3990, 109}, {3994, 109}, {4002, 110}, {4039, 110}, {4080, 111}, {4121, 111},
    {4166, 112}, {4206, 112}, {4250, 113}, {4293, 113}, {4340, 114}, {4385, 114},
    {4434, 115}, {4438, 115}, {4446, 116}, {4450, 116}, {4458, 117}, {4462, 117},
    {4470, 118}, {4474, 118}, {4482, 119}, {4486, 119}, {4494, 120}, {4498, 120},
    {4506, 121}, {4510, 121}, {4518, 122}, {4529, 122}, {4544, 123}, {4548, 123},
    {4556, 124}, {4593, 124}, {4634, 125}, {4677, 125}, {4724, 126}, {4769, 126},
    {4818, 127}, {4855, 127}, {4896, 128}, {4939, 128}, {4986, 129}, {5031, 129},
    {5080, 130}, {5082, 130}, {5088, 131}, {5125, 131}, {5166, 132}, {5209, 132},
    {5256, 133}, {5301, 133}, {5350, 134}, {5387, 134}, {5428, 135}, {5471, 135},
    {5518, 136}, {5563, 136}, {5612, 137}, {5615, 137}, {5622, 138}, {5625, 138},
    {5632, 139}, {5669, 139}, {5710, 140}, {5751, 140}, {5796, 141}, {5836, 141},
    {5880, 142}, {5923, 142}, {5970, 143}, {6015, 143}, {6064, 144}, {6067, 144},
    {6074, 145}, {6111, 145}, {6152, 146}, {6195, 146}, {6242, 147}, {6287, 147},
    {6336, 148}, {6373, 148}, {6414, 149}, {6457, 149}, {6504, 150}, {6549, 150},
    {6598, 151}, {6601, 151}, {6608, 152}, {6611, 152}, {6618, 153}, {6621, 153},
    {6628, 154}, {6665, 154}, {6706, 155}, {6749, 155}, {6796, 156}, {6841, 156},
    {6890, 157}, {6927, 157}, {6968, 158}, {7011, 158}, {7058, 159}, {7103, 159},
    {7152, 160}, {7189, 160}, {7230, 161}, {7273, 161}, {7320, 162}, {7365, 162},
    {7414, 163}, {7451, 163}, {7492, 164}, {7535, 164}, {7582, 165}, {7627, 165},
    {7676, 166}, {7713, 166}, {7754, 167}, {7797, 167}, {7844, 168}, {7889, 168},
    {7938, 169}, {7940, 169}, {7946, 170}, {7949, 170}, {7956, 171}, {7959, 171},
    {7966, 172}, {8003, 172}, {8044, 173}, {8087, 173}, {8134, 174}, {8179, 174},
    {8228, 175}, {8231, 175}, {8238, 176}, {8241, 176}, {8248, 177}, {8251, 177},
    {8258, 178}, {8295, 178}, {8336, 179}, {8379, 179}, {8426, 180}, {8471, 180},
    {8520, 181}, {8557, 181}, {8598, 182}, {8641, 182}, {8688, 183}, {8733, 183},
    {8782, 184}, {8785, 184}, {8792, 185}, {8829, 185}, {8870, 186}, {8913, 186},
    {8960, 187}, {9005, 187}, {9054, 188}, {9091, 188}, {9132, 189}, {9173, 189},
    {9218, 190}, {9258, 190}, {9302, 191}, {9345, 191}, {9392, 192}, {9437, 192},
    {9486, 193}, {9523, 193}, {9564, 194}, {9607, 194}, {9654, 195}, {9699, 195},
    {9748, 196}, {9750, 196}, {9756, 197}, {9759, 197}, {9766, 198}, {9770, 198},
    {9778, 199}, {9815, 199}, {9856, 200}, {9899, 200}, {9946, 201}, {9991, 201},
    {10040, 202}, {10077, 202}, {10118, 203}, {10161, 203}, {10208, 204}, {10253, 204},
    {10302, 205}, {10339, 205}, {10380, 206}, {10423, 206}, {10470, 207}, {10515, 207},
    {10564, 208}, {10567, 208}, {10574, 209}, {10611, 209}, {10652, 210}, {10695, 210},
    {10742, 211}, {10787, 211}, {10836, 212}, {10879, 212}, {10926, 213}, {10929, 213},
    {10936, 214}, {10939, 214}, {10946, 215}, {10983, 215}, {11024, 216}, {11067, 216},
    {11114, 217}, {11159, 217}, {11208, 218}, {11245, 218}, {11286, 219}, {11329, 219},
    {11376, 220}, {11421, 220}, {11470, 221}, {11507, 221}, {11548, 222}, {11591, 222},
    {11638, 223}, {11683, 223}, {11732, 224}, {11769, 224}, {11810, 225}, {11853, 225},
    {11900, 226}, {11945, 226}, {11994, 227}, {11996, 227}, {12002, 228}, {12006, 228},
    {12014, 229}, {12017, 229}, {12024, 230}, {12061, 230}, {12102, 231}, {12143, 231},
    {12188, 232}, {12228, 232}, {12272, 233}, {12315, 233}, {12362, 234}, {12407, 234},
    {12456, 235}, {12459, 235}, {12466, 236}, {12503, 236}, {12544, 237}, {12587, 237},
    {12634, 238}, {12679, 238}, {12728, 239}, {12731, 239}, {12738, 240}, {12775, 240},
    {12816, 241}, {12859, 241}, {12906, 242}, {12951, 242}, {13000, 243}, {13003, 243},
    {13010, 244}, {13013, 244}, {13020, 245}, {13023, 245}, {13030, 246}, {13033, 246},
    {13040, 247}, {13077, 247}, {13118, 248}, {13159, 248}, {13204, 249}, {13244, 249},
    {13288, 250}, {13331, 250}, {13378, 251}, {13423, 251}, {13472, 252}, {13475, 252},
    {13482, 253}, {13519, 253}, {13560, 254}, {13603, 254}, {13650, 255}, {13695, 255},
    {13744, 256}, {13781, 256}, {13822, 257}, {13865, 257}, {13912, 258}, {13957, 258},
    {14006, 259}, {14043, 259}, {14084, 260}, {14127, 260}, {14174, 261}, {14219, 261},
    {14268, 262}, {14270, 262}, {14276, 263}, {14279, 263}, {14286, 264}, {14289, 264},
    {14296, 265}, {14333, 265}, {14374, 266}, {14417, 266}, {14464, 267}, {14509, 267},
    {14558, 268}, {14561, 268}, {14568, 269}, {14605, 269}, {14646, 270}, {14689, 270},
    {14736, 271}, {14781, 271}, {14830, 272}, {14833, 272}, {14840, 273}, {14843, 273},
    {14850, 274}, {14853, 274}, {14860, 275}, {14863, 275}, {14870, 276}, {14873, 276},
    {14880, 277}, {14917, 277}, {14958, 278}, {15001, 278}, {15048, 279}, {15093, 279},
    {15142, 280}, {15179, 280}, {15220, 281}, {15263, 281}, {15310, 282}, {15355, 282},
    {15404, 283}, {15406, 283}, {15412, 284}, {15415, 284}, {15422, 285}, {15426, 285},
    {15434, 286}, {15471, 286}, {15512, 287}, {15555, 287}, {15602, 288}, {15647, 288},
    {15696, 289}, {15733, 289}, {15774, 290}, {15817, 290}, {15864, 291}, {15909, 291},
    {15958, 292}, {15995, 292}, {16036, 293}, {16079, 293}, {16126, 294}, {16171, 294},
    {16220, 295}, {16223, 295}, {16230, 296}, {16267, 296}, {16308, 297}, {16351, 297},
    {16398, 298}, {16443, 298}, {16492, 299}, {16495, 299}, {16502, 300}, {16539, 300},
    {16580, 301}, {16621, 301}, {16666, 302}, {16706, 302}, {16750, 303}, {16793, 303},
    {16840, 304}, {16885, 304}, {16934, 305}, {16937, 305}, {16944, 306}, {16981, 306},
    {17022, 307}, {17065, 307}, {17112, 308}, {17157, 308}, {17206, 309}, {17209, 309},
    {17216, 310}, {17219, 310}, {17226, 311}, {17263, 311}, {17304, 312}, {17347, 312},
    {17394, 313}, {17439, 313}, {17488, 314}, {17525, 314}, {17566, 315}, {17607, 315},
    {17652, 316}, {17692, 316}, {17736, 317}, {17779, 317}, {17826, 318}, {17871, 318},
    {17920, 319}, {17957, 319}, {17998, 320}, {18041, 320}, {18088, 321}, {18133, 321},
    {18182, 322}, {18219, 322}, {18260, 323}, {18303, 323}, {18350, 324}, {18395, 324},
    {18444, 325}, {18481, 325}, {18522, 326}, {18565, 326}, {18612, 327}, {18614, 327},
    {18620, 328}, {18623, 328}, {18630, 329}, {18634, 329}, {18642, 330}, {18645, 330},
    {18652, 331}, {18655, 331}, {18662, 332}, {18665, 332}, {18672, 333}, {18709, 333},
    {18750, 334}, {18793, 334}, {18840, 335}, {18885, 335}, {18934, 336}, {18937, 336},
    {18944, 337}, {18981, 337}, {19022, 338}, {19063, 338}, {19108, 339}, {19148, 339},
    {19192, 340}, {19235, 340}, {19282, 341}, {19327, 341}, {19376, 342}, {19379, 342},
    {19386, 343}, {19423, 343}, {19464, 344}, {19507, 344}, {19554, 345}, {19599, 345},
    {19648, 346}, {19685, 346}, {19726, 347}, {19769, 347}, {19816, 348}, {19861, 348},
    {19910, 349}, {19947, 349}, {19988, 350}, {20031, 350}, {20078, 351}, {20115, 351},
    {20156, 352}, {20199, 352}, {20246, 353}, {20291, 353}, {20340, 354}, {20377, 354},
    {20418, 355}, {20461, 355}, {20508, 356}, {20553, 356}, {20602, 357}, {20639, 357},
    {20680, 358}, {20721, 358}, {20766, 359}, {20806, 359}, {20850, 360}, {20893, 360},
    {20940, 361}, {20985, 361}, {21034, 362}, {21071, 362}, {21112, 363}, {21155, 363},
    {21202, 364}, {21247, 364}, {21296, 365}, {21333, 365}, {21374, 366}, {21417, 366},
    {21464, 367}, {21509, 367}, {21558, 368}, {21595, 368}, {21636, 369}, {21679, 369},
    {21726, 370}, {21771, 370}, {21820, 371}, {21857, 371}, {21898, 372}, {21939, 372},
    {21984, 373}, {22024, 373}, {22068, 374}, {22111, 374}, {22158, 375}, {22203, 375},
    {22252, 376}, {22289, 376}, {22330, 377}, {22373, 377}, {22420, 378}, {22457, 378},
    {22498, 379}, {22541, 379}, {22588, 380}, {22633, 380}, {22682, 381}, {22719, 381},
    {22760, 382}, {22803, 382}, {22850, 383}, {22895, 383}, {22944, 384}, {22981, 384},
    {23022, 385}, {23063, 385}, {23108, 386}, {23148, 386}, {23192, 387}, {23235, 387},
    {23282, 388}, {23327, 388}, {23376, 389}, {23413, 389}, {23454, 390}, {23495, 390},
    {23540, 391}, {23580, 391}, {23624, 392}, {23667, 392}, {23714, 393}, {23759, 393},
    {23808, 394}, {23845, 394}, {23886, 395}, {23929, 395}, {23976, 396}, {24021, 396},
    {24070, 397}, {24107, 397}, {24148, 398}, {24191, 398}, {24238, 399}, {24283, 399},
    {24332, 400}, {24369, 400}, {24410, 401}, {24453, 401}, {24500, 402}, {24545, 402},
    {24594, 403}, {24631, 403}, {24672, 404}, {24715, 404}, {24762, 405}, {24799, 405},
    {24840, 406}, {24881, 406}, {24926, 407}, {24966, 407}, {25010, 408}, {25053, 408},
    {25100, 409}, {25145, 409}, {25194, 410}, {25203, 410}, {25216, 411}, {25230, 411},
    {25248, 412}, {25265, 412}, {25286, 413}, {25290, 413}, {25298, 414}, {25309, 414},
    {25324, 415}, {25330, 415}, {25340, 416}, {25350, 416}, {25364, 417}, {25379, 417},
    {25398, 418}, {25405, 418}, {25416, 419}, {25422, 419}, {25432, 420}, {25442, 420},
    {25456, 421}, {25468, 421}, {25484, 422}, {25488, 422}, {25496, 423}, {25509, 423},
    {25526, 424}, {25539, 424}, {25556, 24}, {25562, 24}, {25572, 425}, {25578, 425},
    {25588, 426}, {25598, 426}, {25612, 427}, {25621, 427}, {25634, 428}, {25644, 428},
    {25658, 429}, {25695, 429}, {25736, 430}, {25779, 430}, {25826, 431}, {25871, 431},
    {25920, 432}, {25957, 432}, {25998, 433}, {26041, 433}, {26088, 434}, {26125, 434},
    {26166, 435}, {26207, 435}, {26252, 436}, {26292, 436}, {26336, 437}, {26379, 437},
    {26426, 438}, {26471, 438}, {26520, 439}, {26557, 439}, {26598, 440}, {26641, 440},
    {26688, 441}, {26725, 441}, {26766, 442}, {26809, 442}, {26856, 443}, {26901, 443},
    {26950, 444}, {26955, 444}, {26964, 445}, {26973, 445}, {26986, 446}, {26997, 446},
    {27012, 447}, {27022, 447}, {27036, 448}, {27073, 448}, {27114, 449}, {27157, 449},
    {27204, 450}, {27249, 450}, {27298, 451}, {27311, 451}, {27328, 452}, {27344, 452},
    {27364, 453}, {27372, 453}, {27384, 454}, {27395, 454}, {27410, 455}, {27419, 455},
    {27432, 456}, {27441, 456}, {27454, 457}, {27465, 457}, {27480, 458}, {27490, 458},
    {27504, 459}, {27514, 459}, {27528, 460}, {27540, 460}, {27556, 461}, {27560, 461},
    {27568, 462}, {27579, 462}, {27594, 463}, {27612, 463}, {27634, 464}, {27639, 464},
    {27648, 465}, {27657, 465}, {27670, 466}, {27679, 466}, {27692, 467}, {27700, 467},
    {27712, 468}, {27723, 468}, {27738, 469}, {27747, 469}, {27760, 470}, {27762, 470},
    {27768, 471}, {27805, 471}, {27846, 472}, {27889, 472}, {27936, 473}, {27973, 473},
    {28014, 474}, {28057, 474}, {28104, 475}, {28149, 475}, {28198, 476}, {28235, 476},
    {28276, 477}, {28319, 477}, {28366, 478}, {28411, 478}, {28460, 479}, {28497, 479},
    {28538, 480}, {28581, 480}, {28628, 481}, {28673, 481}, {28722, 482}, {28759, 482},
    {28800, 483}, {28843, 483}, {28890, 484}, {28927, 484}, {28968, 485}, {29009, 485},
    {29054, 486}, {29094, 486}, {29138, 487}, {29181, 487}, {29228, 488}, {29273, 488},
    {29322, 489}, {29330, 489}, {29342, 490}, {29357, 490}, {29376, 491}, {29384, 491},
    {29396, 492}, {29433, 492}, {29474, 493}, {29517, 493}, {29564, 494}, {29609, 494},
    {29658, 495}, {29661, 495}, {29668, 496}, {29705, 496}, {29746, 497}, {29789, 497},
    {29836, 498}, {29873, 498}, {29914, 499}, {29957, 499}, {30004, 500}, {30049, 500},
    {30098, 501}, {30135, 501}, {30176, 502}, {30219, 502}, {30266, 503}, {30311, 503},
    {30360, 504}, {30397, 504}, {30438, 505}, {30481, 505}, {30528, 506}, {30573, 506},
    {30622, 507}, {30659, 507}, {30700, 508}, {30743, 508}, {30790, 509}, {30835, 509},
    {30884, 510}, {30892, 510}, {30904, 511}, {30913, 511}, {30926, 512}, {30941, 512},
    {30960, 513}, {30969, 513}, {30982, 514}, {30996, 514}, {31014, 515}, {31024, 515},
    {31038, 516}, {31046, 516}, {31058, 517}, {31072, 517}, {31090, 518}, {31100, 518},
    {31114, 519}, {31126, 519}, {31142, 520}, {31154, 520}, {31170, 521}, {31176, 521},
    {31186, 522}, {31195, 522}, {31208, 523}, {31214, 523}, {31224, 524}, {31231, 524},
    {31242, 525}, {31249, 525}, {31260, 526}, {31267, 526}, {31278, 527}, {31285, 527},
    {31296, 528}, {31303, 528}, {31314, 529}, {31331, 529}, {31352, 530}, {31361, 530},
    {31374, 531}, {31385, 531}, {31400, 532}, {31418, 532}, {31440, 533}, {31463, 533},
    {31490, 534}, {31505, 534}, {31524, 535}, {31539, 535}, {31558, 536}, {31573, 536},
    {31592, 537}, {31608, 537}, {31628, 538}, {31641, 538}, {31658, 539}, {31670, 539},
    {31686, 540}, {31693, 540}, {31704, 541}, {31719, 541}, {31738, 542}, {31750, 542},
    {31766, 543}, {31784, 543}, {31806, 544}, {31812, 544}, {31822, 545}, {31825, 545},
    {31832, 546}, {31869, 546}, {31910, 547}, {31953, 547}, {32000, 548}, {32045, 548},
    {32094, 549}, {32131, 549}, {32172, 550}, {32215, 550}, {32262, 551}, {32307, 551},
    {32356, 552}, {32393, 552}, {32434, 553}, {32477, 553}, {32524, 554}, {32569, 554},
    {32618, 555}, {32655, 555}, {32696, 556}, {32739, 556}, {32786, 557}, {32831, 557},
    {32880, 558}, {32917, 558}, {32958, 559}, {33001, 559}, {33048, 560}, {33093, 560},
    {33142, 561}, {33179, 561}, {33220, 562}, {33261, 562}, {33306, 563}, {33346, 563},
    {33390, 564}, {33433, 564}, {33480, 565}, {33525, 565}, {33574, 566}, {33611, 566},
    {33652, 567}, {33695, 567}, {33742, 568}, {33787, 568}, {33836, 569}, {33844, 569},
    {33856, 570}, {33866, 570}, {33880, 571}, {33895, 571}, {33914, 572}, {33928, 572},
    {33946, 573}, {33960, 573}, {33978, 574}, {33992, 574}, {34010, 575}, {34022, 575},
    {34038, 576}, {34054, 576}, {34074, 577}, {34092, 577}, {34114, 578}, {34122, 578},
    {34134, 579}, {34171, 579}, {34212, 580}, {34255, 580}, {34302, 581}, {34347, 581},
    {34396, 582}, {34405, 582}, {34418, 583}, {34426, 583}, {34438, 584}, {34449, 584},
    {34464, 585}, {34478, 585}, {34496, 586}, {34512, 586}, {34532, 587}, {34542, 587},
    {34556, 588}, {34570, 588}, {34588, 589}, {34594, 589}, {34604, 590}, {34608, 590},
    {34616, 591}, {34618, 591}, {34624, 592}, {34661, 592}, {34702, 593}, {34745, 593},
    {34792, 594}, {34837, 594}, {34886, 595}, {34923, 595}, {34964, 596}, {35007, 596},
    {35054, 597}, {35099, 597}, {35148, 598}, {35185, 598}, {35226, 599}, {35267, 599},
    {35312, 600}, {35352, 600}, {35396, 601}, {35439, 601}, {35486, 602}, {35531, 602},
    {35580, 603}, {35617, 603}, {35658, 604}, {35701, 604}, {35748, 605}, {35793, 605},
    {35842, 606}, {35879, 606}, {35920, 607}, {35961, 607}, {36006, 608}, {36046, 608},
    {36090, 609}, {36133, 609}, {36180, 610}, {36225, 610}, {36274, 611}, {36311, 611},
    {36352, 612}, {36395, 612}, {36442, 613}, {36487, 613}, {36536, 614}, {36541, 614},
    {36550, 615}, {36560, 615}, {36574, 616}, {36611, 616}, {36652, 617}, {36695, 617},
    {36742, 618}, {36787, 618}, {36836, 619}, {36843, 619}, {36854, 620}, {36891, 620},
    {36932, 621}, {36973, 621}, {37018, 622}, {37058, 622}, {37102, 623}, {37145, 623},
    {37192, 624}, {37237, 624}, {37286, 625}, {37323, 625}, {37364, 626}, {37407, 626},
    {37454, 627}, {37499, 627}, {37548, 628}, {37585, 628}, {37626, 629}, {37667, 629},
    {37712, 630}, {37752, 630}, {37796, 631}, {37839, 631}, {37886, 632}, {37931, 632},
    {37980, 633}, {37989, 633}, {38002, 634}, {38013, 634}, {38028, 635}, {38037, 635},
    {38050, 636}, {38068, 636}, {38090, 637}, {38100, 637}, {38114, 638}, {38126, 638},
    {38142, 639}, {38179, 639}, {38220, 640}, {38263, 640}, {38310, 641}, {38355, 641},
    {38404, 642}, {38441, 642}, {38482, 643}, {38525, 643}, {38572, 644}, {38617, 644},
    {38666, 645}, {38673, 645}, {38684, 646}, {38699, 646}, {38718, 647}, {38734, 647},
    {38754, 648}, {38759, 648}, {38768, 649}, {38780, 649}, {38796, 650}, {38807, 650},
    {38822, 651}, {38844, 651}, {38870, 652}, {38878, 652}, {38890, 653}, {38899, 653},
    {38912, 567}, {38917, 567}, {38926, 655}, {38942, 655}, {38962, 569}, {38970, 569},
    {38982, 656}, {38996, 656}, {39014, 657}, {39025, 657}, {39040, 658}, {39052, 658},
    {39068, 659}, {39080, 659}, {39096, 660}, {39112, 660}, {39132, 661}, {39149, 661},
    {39170, 662}, {39182, 662}, {39198, 663}, {39203, 663}, {39212, 664}, {39226, 664},
    {39244, 665}, {39254, 665}, {39268, 666}, {39273, 666}, {39282, 667}, {39288, 667},
    {39298, 668}, {39312, 668}, {39330, 669}, {39335, 669}, {39344, 670}, {39349, 670},
    {39358, 671}, {39363, 671}, {39372, 672}, {39377, 672}, {39386, 673}, {39404, 673},
    {39426, 674}, {39439, 674}, {39456, 675}, {39477, 675}, {39502, 676}, {39521, 676},
    {39544, 677}, {39562, 677}, {39584, 678}, {39602, 678}, {39624, 679}, {39642, 679},
    {39664, 680}, {39680, 680}, {39700, 681}, {39722, 681}, {39748, 682}, {39764, 682},
    {39784, 683}, {39804, 683}, {39828, 684}, {39840, 684}, {39856, 685}, {39869, 685},
    {39886, 686}, {39898, 686}, {39914, 687}, {39926, 687}, {39942, 688}, {39954, 688},
    {39970, 689}, {39982, 689}, {39998, 690}, {40010, 690}, {40026, 691}, {40038, 691},
    {40054, 692}, {40066, 692}, {40082, 693}, {40094, 693}, {40110, 694}, {40130, 694},
    {40154, 695}, {40163, 695}, {40176, 696}, {40196, 696}, {40220, 697}, {40235, 697},
    {40254, 698}, {40272, 698}, {40294, 699}, {40309, 699}, {40328, 700}, {40342, 700},
    {40360, 701}, {40372, 701}, {40388, 702}, {40401, 702}, {40418, 703}, {40431, 703},
    {40448, 704}, {40460, 704}, {40476, 705}, {40488, 705}, {40504, 706}, {40516, 706},
    {40532, 707}, {40544, 707}, {40560, 708}, {40572, 708}, {40588, 709}, {40600, 709},
    {40616, 710}, {40628, 710}, {40644, 711}, {40656, 711}, {40672, 712}, {40676, 712},
    {40684, 713}, {40700, 713}, {40720, 714}, {40733, 714}, {40750, 715}, {40762, 715},
    {40778, 716}, {40788, 716}, {40802, 717}, {40818, 717}, {40838, 718}, {40854, 718},
    {40874, 719}, {40891, 719}, {40912, 720}, {40929, 720}, {40950, 721}, {40967, 721},
    {40988, 722}, {41005, 722}, {41026, 723}, {41043, 723}, {41064, 724}, {41081, 724},
    {41102, 725}, {41118, 725}, {41138, 726}, {41154, 726}, {41174, 727}, {41190, 727},
    {41210, 728}, {41226, 728}, {41246, 729}, {41262, 729}, {41282, 730}, {41298, 730},
    {41318, 731}, {41334, 731}, {41354, 732}, {41370, 732}, {41390, 733}, {41403, 733},
    {41420, 734}, {41430, 734}, {41444, 735}, {41467, 735}, {41494, 736}, {41497, 736},
    {41504, 737}, {41514, 737}, {41528, 738}, {41535, 738}, {41546, 739}, {41551, 739},
    {41560, 740}, {41569, 740}, {41582, 741}, {41590, 741}, {41602, 742}, {41614, 742},
    {41630, 743}, {41641, 743}, {41656, 744}, {41661, 744}, {41670, 745}, {41679, 745},
    {41692, 746}, {41700, 746}, {41712, 747}, {41720, 747}, {41732, 464}, {41738, 464},
    {41748, 748}, {41755, 748}, {41766, 749}, {41773, 749}, {41784, 751}, {41789, 750},
    {41799, 750}, {41813, 751}, {41822, 752}, {41832, 752}, {41846, 753}, {41858, 753},
    {41874, 754}, {41885, 754}, {41900, 755}, {41916, 755}, {41936, 756}, {41948, 756},
    {41964, 757}, {41975, 757}, {41990, 759}, {41995, 758}, {42003, 758}, {42015, 759},
    {42024, 760}, {42040, 760}, {42060, 761}, {42067, 761}, {42078, 762}, {42087, 762},
    {42100, 763}, {42111, 763}, {42126, 764}, {42132, 764}, {42142, 765}, {42154, 765},
    {42170, 766}, {42183, 766}, {42200, 767}, {42214, 767}, {42232, 768}, {42237, 768},
    {42246, 442}, {42252, 442}, {42262, 270}, {42268, 270}, {42278, 770}, {42283, 770},
    {42292, 771}, {42302, 771}, {42316, 772}, {42334, 772}, {42356, 773}, {42373, 773},
    {42394, 774}, {42399, 774}, {42408, 775}, {42418, 775}, {42432, 776}, {42448, 776},
    {42468, 777}, {42483, 777}, {42502, 778}, {42522, 778}, {42546, 779}, {42563, 779},
    {42584, 780}, {42596, 780}, {42612, 781}, {42619, 781}, {42630, 782}, {42637, 782},
    {42648, 783}, {42663, 783}, {42682, 784}, {42697, 784}, {42716, 785}, {42723, 785},
    {42734, 786}, {42737, 786}, {42744, 787}, {42752, 787}, {42764, 788}, {42770, 788},
    {42780, 789}, {42791, 789}, {42806, 790}, {42814, 790}, {42826, 791}, {42833, 791},
    {42844, 792}, {42851, 792}, {42862, 793}, {42868, 793}, {42878, 182}, {42881, 182},
    {42888, 794}, {42896, 794}, {42908, 795}, {42918, 795}, {42932, 796}, {42945, 796},
    {42962, 797}, {42977, 797}, {42996, 798}, {43001, 798}, {43010, 799}, {43019, 799},
    {43032, 800}, {43042, 800}, {43056, 801}, {43062, 801}, {43072, 802}, {43078, 802},
    {43088, 803}, {43097, 803}, {43110, 804}, {43118, 804}, {43130, 805}, {43144, 805},
    {43162, 806}, {43175, 806}, {43192, 807}, {43197, 807}, {43206, 808}, {43217, 808},
    {43232, 809}, {43244, 809}, {43260, 810}, {43270, 810}, {43284, 811}, {43305, 811},
    {43330, 38}, {43336, 38}, {43346, 813}, {43357, 813}, {43372, 814}, {43382, 814},
    {43396, 815}, {43405, 815}, {43418, 38}, {43427, 38}, {43440, 816}, {43453, 816},
    {43470, 817}, {43482, 817}, {43498, 818}, {43508, 818}, {43522, 819}, {43525, 819},
    {43532, 820}, {43536, 820}, {43544, 821}, {43548, 821}, {43556, 822}, {43568, 822},
    {43584, 823}, {43594, 823}, {43608, 824}, {43616, 824}, {43628, 825}, {43643, 825},
    {43662, 826}, {43675, 826}, {43692, 827}, {43696, 827}, {43704, 828}, {43710, 828},
    {43720, 669}, {43729, 669}, {43742, 829}, {43749, 829}, {43760, 830}, {43764, 830},
    {43772, 831}, {43786, 831}, {43804, 832}, {43811, 832}, {43822, 833}, {43830, 833},
    {43842, 834}, {43854, 834}, {43870, 835}, {43877, 835}, {43888, 836}, {43899, 836},
    {43914, 837}, {43926, 837}, {43942, 260}, {43947, 260}, {43956, 838}, {43968, 838},
    {43984, 839}, {43992, 839}, {44004, 840}, {44014, 840}, {44028, 841}, {44038, 841},
    {44052, 842}, {44072, 842}, {44096, 843}, {44115, 843}, {44138, 844}, {44156, 844},
    {44178, 845}, {44189, 845}, {44204, 846}, {44219, 846}, {44238, 847}, {44249, 847},
    {44264, 848}, {44274, 848}, {44288, 849}, {44298, 849}, {44312, 850}, {44321, 850},
    {44334, 851}, {44343, 851}, {44356, 852}, {44363, 852}, {44374, 853}, {44384, 853},
    {44398, 854}, {44410, 854}, {44426, 890}, {44434, 890}, {44446, 855}, {44452, 855},
    {44462, 856}, {44480, 856}, {44502, 857}, {44508, 857}, {44518, 858}, {44524, 858},
    {44534, 859}, {44540, 859}, {44550, 860}, {44555, 860}, {44564, 861}, {44572, 861},
    {44584, 862}, {44593, 862}, {44606, 863}, {44615, 863}, {44628, 864}, {44636, 864},
    {44648, 865}, {44656, 865}, {44668, 866}, {44676, 866}, {44688, 867}, {44696, 867},
    {44708, 868}, {44716, 868}, {44728, 869}, {44736, 869}, {44748, 870}, {44756, 870},
    {44768, 871}, {44776, 871}, {44788, 366}, {44795, 872}, {44806, 873}, {44811, 873},
    {44820, 874}, {44835, 874}, {44854, 875}, {44879, 875}, {44908, 876}, {44918, 876},
    {44932, 877}, {44947, 877}, {44966, 878}, {44980, 878}, {44998, 879}, {45014, 879},
    {45034, 880}, {45049, 880}, {45068, 881}, {45083, 881}, {45102, 882}, {45116, 882},
    {45134, 883}, {45143, 883}, {45156, 884}, {45161, 884}, {45170, 885}, {45178, 885},
    {45190, 886}, {45195, 886}, {45204, 887}, {45214, 887}, {45228, 888}, {45251, 888},
    {45278, 889}, {45295, 889}, {45316, 890}, {45319, 890}, {45326, 891}, {45332, 891},
    {45342, 892}, {45357, 892}, {45376, 893}, {45384, 893}, {45396, 894}, {45413, 894},
    {45434, 895}, {45438, 895}, {45446, 896}, {45453, 896}, {45464, 897}, {45477, 897},
    {45494, 890}, {45502, 890}, {45514, 899}, {45530, 899}, {45550, 900}, {45561, 900},
    {45576, 901}, {45580, 901}, {45588, 902}, {45595, 902}, {45606, 903}, {45617, 903},
    {45632, 904}, {45640, 904}, {45652, 905}, {45657, 905}, {45666, 906}, {45672, 906},
    {45682, 907}, {45703, 907}, {45728, 908}, {45733, 908}, {45742, 909}, {45747, 909},
};

static int icon_lookup_cmp(const void *key_ptr, const void *elem_ptr) {
    const char *key = (const char *)key_ptr;
    const icon_lookup_t *elem = (const icon_lookup_t *)elem_ptr;
    return strcmp(key, s_icon_lookup_keys + elem->key_off);
}

uint16_t lookup_stock_icon_id(const char *name_or_guid) {
    if (!name_or_guid || !name_or_guid[0]) return 0;

    const char *slash = strrchr(name_or_guid, '/');
    const char *base = slash ? slash + 1 : name_or_guid;

    char low[80] = {0};
    for (int i = 0; base[i] && i < 79; i++) {
        low[i] = (char)tolower((unsigned char)base[i]);
    }

    const icon_lookup_t *match = (const icon_lookup_t *)bsearch(
        low,
        s_icon_lookup,
        sizeof(s_icon_lookup) / sizeof(s_icon_lookup[0]),
        sizeof(s_icon_lookup[0]),
        icon_lookup_cmp
    );

    if (match) return match->id;

    /* If has .png, try stripping it */
    char *dot = strrchr(low, '.');
    if (dot && strcmp(dot, ".png") == 0) {
        *dot = '\0';
        match = (const icon_lookup_t *)bsearch(
            low,
            s_icon_lookup,
            sizeof(s_icon_lookup) / sizeof(s_icon_lookup[0]),
            sizeof(s_icon_lookup[0]),
            icon_lookup_cmp
        );
        if (match) return match->id;
    }

    return 0;
}
