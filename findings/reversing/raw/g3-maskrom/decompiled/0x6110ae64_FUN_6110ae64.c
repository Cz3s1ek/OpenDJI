
undefined4 FUN_6110ae64(int param_1,uint param_2,int param_3)

{
  int iVar1;
  int iVar2;
  int iVar3;
  undefined4 uVar4;
  int iVar5;
  int iVar6;
  int iVar7;
  int iVar8;
  int *piVar9;
  uint uVar10;
  uint uVar11;
  int iVar12;
  uint uVar13;
  undefined4 local_634;
  undefined1 auStack_630 [16];
  undefined1 auStack_620 [32];
  undefined1 auStack_600 [32];
  undefined1 auStack_5e0 [440];
  undefined1 auStack_428 [4];
  int aiStack_424 [256];
  
  iVar7 = *(int *)(param_1 + 0x10);
  iVar5 = *(int *)(param_1 + 0x14);
  FUN_61108834(auStack_630,0,0x10);
  uVar10 = *(uint *)(param_1 + 0x9c);
  local_634 = 0;
  if (0x20 < uVar10) {
    FUN_61109434(DAT_6110b044);
    return 0xfffffffb;
  }
  if (param_3 != 0) {
    if ((param_2 & 0x20) == 0) {
      param_3 = 0;
    }
    else if ((int)(param_2 << 0x19) < 0) {
      param_3 = param_3 + (uVar10 + 0x12) * 0x20;
    }
  }
  iVar3 = *(int *)(param_1 + 0x98);
  FUN_611087a6(auStack_600,param_1 + 0xa0,0x20);
  FUN_611087a6(auStack_428,param_1 + 0xc0,uVar10 << 5);
  if ((*(int *)(param_1 + 0x2c) == 0) || (-1 < (int)(param_2 << 0x1e))) {
    uVar4 = 0x11000000;
  }
  else {
    iVar1 = FUN_61102c7c();
    if (iVar1 == 0) {
      iVar1 = FUN_6110b39c(*(undefined4 *)(param_1 + 0x2c),&local_634);
      if (iVar1 == 0) {
        FUN_61109434(DAT_6110b04c,*(undefined4 *)(param_1 + 0x2c));
        return 0xfffffff9;
      }
      if ((*(int *)(iVar1 + 8) << 0x1f < 0) && (-1 < (int)(param_2 << 0x17))) {
        FUN_61109434(DAT_6110b050);
        return 0xfffffff8;
      }
      iVar1 = FUN_6110ac88(0,auStack_630,param_1 + 0x30,0x10,0x1180,local_634,0,0);
      if (iVar1 != 0) {
        uVar4 = DAT_6110b054;
        goto LAB_6110af4e;
      }
    }
    uVar4 = DAT_6110b048;
  }
  iVar1 = FUN_6110ab4c(auStack_5e0,uVar4,auStack_630,0,0);
  if (iVar1 == 0) {
    iVar1 = FUN_6110abc8(auStack_5e0,*(undefined4 *)(param_1 + 0x18));
    if (iVar1 == 0) {
      piVar9 = aiStack_424 + 3;
      iVar1 = 0;
      for (uVar11 = 0; uVar11 != uVar10; uVar11 = uVar11 + 1) {
        iVar8 = piVar9[-2];
        iVar6 = piVar9[-3];
        uVar13 = iVar8 + 0x1fU & 0xffffffe0;
        if ((param_2 & 0x10) == 0) {
          if (param_3 == 0) {
            iVar12 = 0;
          }
          else {
            iVar12 = param_3 + iVar6;
          }
        }
        else {
          iVar12 = *piVar9;
        }
        iVar2 = FUN_61109468(piVar9 + -4,DAT_6110b060,4);
        if (iVar2 == 0) {
          *DAT_6110b064 = iVar8;
        }
        iVar6 = FUN_6110abd8(auStack_5e0,iVar12,param_1 + iVar7 + iVar5 + iVar6,uVar13,
                             uVar11 == uVar10 - 1);
        if (iVar6 != 0) {
          uVar4 = DAT_6110b068;
          goto LAB_6110af4e;
        }
        if ((int)(param_2 << 0x1c) < 0) {
          iVar6 = FUN_6110c110(iVar12,uVar13);
          iVar1 = iVar1 + iVar6;
        }
        piVar9 = piVar9 + 8;
      }
      iVar5 = FUN_6110ac38(auStack_5e0,auStack_620);
      if (iVar5 == 0) {
        if (((int)(param_2 << 0x1c) < 0) && (iVar1 != iVar3)) {
          FUN_61109434(DAT_6110b070);
          return 0xfffffff4;
        }
        iVar5 = FUN_61109468(auStack_620,auStack_600,0x20);
        if (iVar5 == 0) {
          return 0;
        }
        FUN_61109434(DAT_6110b074);
        return 0xfffffff3;
      }
      uVar4 = DAT_6110b06c;
    }
    else {
      uVar4 = DAT_6110b05c;
    }
  }
  else {
    uVar4 = DAT_6110b058;
  }
LAB_6110af4e:
  FUN_61109434(uVar4);
  return 0xfffffff7;
}


