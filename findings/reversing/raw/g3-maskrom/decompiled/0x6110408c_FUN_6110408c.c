/* FUN_6110408c @ 0x6110408c (string boot_info) */

undefined4 FUN_6110408c(int param_1,uint param_2,int param_3)

{
  int iVar1;
  undefined4 uVar2;
  
  if (param_2 < 0x401) {
LAB_611040e4:
    if (param_2 < 0x1001) {
      return 0;
    }
LAB_611040ea:
    param_1 = param_1 + 0x18;
    iVar1 = FUN_6110958c(param_1,DAT_61104140);
    if ((iVar1 != 0) && (iVar1 = FUN_6110958c(param_1,DAT_61104144), iVar1 != 0)) {
      if ((param_2 < 0x400001) || (iVar1 = FUN_6110958c(param_1,DAT_61104148), iVar1 != 0)) {
        return 0;
      }
      uVar2 = DAT_6110414c;
      goto LAB_61104118;
    }
  }
  else {
    if (param_3 == -2) {
      uVar2 = DAT_61104124;
      goto LAB_61104118;
    }
    if (param_2 < 0x800001) {
      if (param_2 < 0x400001) goto LAB_611040e4;
    }
    else {
      iVar1 = FUN_6110958c(param_1 + 0x18,DAT_61104128);
      if (iVar1 == 0) {
        uVar2 = DAT_6110412c;
        goto LAB_61104118;
      }
      iVar1 = FUN_6110958c(param_1 + 0x18,DAT_61104130);
      if (iVar1 == 0) {
        uVar2 = DAT_61104134;
        goto LAB_61104118;
      }
    }
    iVar1 = FUN_6110958c(param_1 + 0x18,DAT_61104138);
    if (iVar1 != 0) goto LAB_611040ea;
  }
  uVar2 = DAT_6110413c;
LAB_61104118:
  FUN_611070e8(1,uVar2);
  return 1;
}


