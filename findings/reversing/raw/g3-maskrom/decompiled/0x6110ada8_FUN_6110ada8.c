
undefined4 FUN_6110ada8(int param_1,uint param_2,int param_3)

{
  undefined4 *puVar1;
  int iVar2;
  uint uVar3;
  undefined1 *puVar4;
  int iVar5;
  int iVar6;
  int iVar7;
  int iVar8;
  undefined1 auStack_428 [4];
  int local_424 [256];
  
  puVar4 = auStack_428;
  iVar6 = *(int *)(param_1 + 0x10);
  iVar8 = *(int *)(param_1 + 0x14);
  if ((param_2 & 0x30) != 0) {
    uVar3 = *(uint *)(param_1 + 0x9c);
    if (0x20 < uVar3) {
      FUN_61109434(DAT_6110ae58);
      return 0xfffffffb;
    }
    if (param_3 != 0) {
      if ((param_2 & 0x20) == 0) {
        param_3 = 0;
      }
      else if ((int)(param_2 << 0x19) < 0) {
        param_3 = param_3 + (uVar3 + 0x12) * 0x20;
      }
    }
    FUN_611087a6(auStack_428,param_1 + 0xc0,uVar3 * 0x20);
    puVar1 = DAT_6110ae60;
    for (; puVar4 != auStack_428 + uVar3 * 0x20; puVar4 = puVar4 + 0x20) {
      iVar7 = *(int *)(puVar4 + 4);
      if ((int)(param_2 << 0x1b) < 0) {
        iVar5 = *(int *)(puVar4 + 0x10);
      }
      else if (param_3 == 0) {
        iVar5 = 0;
      }
      else {
        iVar5 = param_3 + iVar7;
      }
      iVar2 = FUN_61109468(puVar4,DAT_6110ae5c,4);
      if (iVar2 == 0) {
        *puVar1 = *(undefined4 *)(puVar4 + 8);
      }
      if (iVar5 != 0) {
        FUN_611087a6(iVar5,iVar8 + iVar6 + param_1 + iVar7,*(undefined4 *)(puVar4 + 8));
      }
    }
  }
  return 0;
}


