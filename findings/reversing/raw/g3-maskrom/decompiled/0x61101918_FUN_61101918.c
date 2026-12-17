
undefined4 FUN_61101918(undefined4 *param_1,int param_2,int param_3,int param_4,int param_5)

{
  uint uVar1;
  uint uVar2;
  int iVar3;
  uint uVar4;
  int iVar5;
  uint uVar6;
  
  uVar1 = param_4 + 3U & 0xfffffffc;
  uVar4 = uVar1;
LAB_6110192c:
  if (uVar1 != 0) goto code_r0x6110192e;
  if ((uVar4 == 0) || (param_5 == 0)) {
    return 0;
  }
  goto LAB_61101966;
code_r0x6110192e:
  if (param_1[0x415] != 0x20) {
    uVar2 = 0x20 - param_1[0x415];
    uVar6 = uVar1 >> 2;
    if (uVar2 <= uVar1 >> 2) {
      uVar6 = uVar2;
    }
    for (uVar2 = 0; uVar2 != uVar6; uVar2 = uVar2 + 1) {
      *param_1 = *(undefined4 *)(param_2 + uVar2 * 4);
    }
    param_2 = param_2 + uVar2 * 4;
    uVar1 = uVar1 + uVar2 * -4;
  }
  if ((uVar4 != 0) && (param_5 != 0)) {
LAB_61101966:
    iVar5 = param_1[0x416];
    if (iVar5 != 0) {
      iVar3 = 0;
      do {
        *(undefined4 *)(param_3 + iVar3 * 4) = param_1[0x100];
        iVar3 = iVar3 + 1;
      } while (iVar3 != iVar5);
      param_3 = param_3 + iVar3 * 4;
      uVar4 = uVar4 + iVar3 * -4;
    }
  }
  goto LAB_6110192c;
}


