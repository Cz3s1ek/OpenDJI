
int FUN_6110b078(int *param_1,uint param_2,int param_3,int param_4,uint param_5,int *param_6,
                undefined4 param_7)

{
  int iVar1;
  undefined4 uVar2;
  int iVar3;
  int iVar4;
  undefined4 local_44;
  undefined1 auStack_40 [32];
  
  if (*param_1 != DAT_6110b214) {
    FUN_61109434(DAT_6110b218,DAT_6110b214);
    return -1;
  }
  if ((param_2 < 0xe0) || (iVar4 = param_1[4], param_2 < (uint)(param_1[6] + iVar4 + param_1[5]))) {
    FUN_61109434(DAT_6110b21c);
    return -2;
  }
  if ((param_3 != 0) && (param_1[0x18] != param_3)) {
    FUN_61109434(DAT_6110b220,param_3);
    return -3;
  }
  if (param_4 != 0) {
    iVar1 = FUN_6110958c(param_1 + 0x10,param_4);
    if (iVar1 != 0) {
      FUN_61109434(DAT_6110b224,param_4,param_1 + 0x10);
      return -4;
    }
  }
  if (*(short *)((int)param_1 + 0x26) == 0) {
    if ((int)(param_5 << 0x16) < 0) goto LAB_6110b118;
    uVar2 = DAT_6110b22c;
  }
  else {
    if ((int)(param_5 << 0x15) < 0) {
LAB_6110b118:
      if (param_6 != (int *)0x0) {
        *param_6 = param_1[0x24];
      }
      if ((int)(param_5 << 0x1f) < 0) {
        local_44 = 0;
        iVar1 = FUN_6110b39c(param_1[10],&local_44);
        if (iVar1 == 0) {
          FUN_61109434(DAT_6110b234,param_1[10]);
          return -7;
        }
        if ((*(int *)(iVar1 + 8) << 0x1f < 0) && (-1 < (int)(param_5 << 0x17))) {
          FUN_61109434(DAT_6110b238);
          return -8;
        }
        iVar1 = FUN_6110ac88(auStack_40,0,param_1,param_1[4],0x11000000,0,0,0);
        if (iVar1 != 0) {
          FUN_61109434(DAT_6110b23c,param_1 + 0x10);
          return -9;
        }
        iVar4 = FUN_6110acd0(iVar4 + (int)param_1,0x180,auStack_40,0x20,local_44);
        if (iVar4 != 0) {
          FUN_61109434(DAT_6110b240,param_1 + 0x10);
          return -10;
        }
      }
      iVar4 = FUN_61103a14(param_1);
      if (iVar4 != 0) {
        FUN_611070e8(0xffffffff,DAT_6110b230,param_4);
        return iVar4;
      }
      if ((param_5 & 3) == 0) {
        iVar4 = FUN_6110ada8(param_1,param_5,param_7);
      }
      else {
        iVar4 = FUN_6110ae64();
      }
      if (iVar4 != 0) {
        return iVar4;
      }
      if (-1 < (int)(param_5 << 0x1d)) {
        return 0;
      }
      iVar3 = param_1[4];
      iVar4 = param_1[5];
      iVar1 = FUN_6110c110(param_1);
      iVar4 = FUN_6110c110((int)param_1 + iVar4 + iVar3,param_1[6]);
      if (iVar4 + iVar1 == 0) {
        return 0;
      }
      FUN_61109434(DAT_6110b244);
      return -0xb;
    }
    uVar2 = DAT_6110b228;
  }
  FUN_61109434(uVar2);
  return -6;
}


