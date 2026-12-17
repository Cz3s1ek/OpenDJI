/* FUN_61103e8c @ 0x61103e8c (string boot_info) */

int FUN_61103e8c(int param_1,int param_2,undefined4 param_3,undefined4 param_4)

{
  int iVar1;
  uint uVar2;
  
  if (param_2 + 1 == 0) {
    return 0;
  }
  param_1 = param_1 + 0x18;
  iVar1 = FUN_6110958c(param_1,DAT_61103ef8,param_2 + 1,param_4,param_4);
  if (((((iVar1 == 0) || (iVar1 = FUN_6110958c(param_1,DAT_61103efc), iVar1 == 0)) ||
       (iVar1 = FUN_6110958c(param_1,DAT_61103f00), iVar1 == 0)) ||
      ((iVar1 = FUN_6110958c(param_1,DAT_61103f04), iVar1 == 0 || (param_2 == -2)))) ||
     ((param_2 == 0xaa ||
      ((iVar1 = FUN_6110958c(param_1,DAT_61103f08), iVar1 == 0 ||
       (iVar1 = FUN_6110958c(param_1,DAT_61103f0c), iVar1 == 0)))))) {
    return 1;
  }
  uVar2 = FUN_6110958c(param_1,DAT_61103f10);
  iVar1 = 1 - uVar2;
  if (1 < uVar2) {
    iVar1 = 0;
  }
  return iVar1;
}


