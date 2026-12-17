/* FUN_61103fd8 @ 0x61103fd8 (string boot_info) */

bool FUN_61103fd8(int *param_1,int param_2)

{
  int iVar1;
  int *piVar2;
  
  piVar2 = param_1 + 6;
  iVar1 = FUN_6110958c(piVar2,DAT_61104060);
  if (iVar1 == 0) {
    iVar1 = 0x10000000;
  }
  else {
    iVar1 = FUN_6110958c(piVar2,DAT_61104064);
    if (iVar1 == 0) {
      iVar1 = 0x10800000;
    }
    else {
      iVar1 = FUN_6110958c(piVar2,DAT_61104068);
      if (iVar1 == 0) {
        iVar1 = 0x10c00000;
      }
      else {
        iVar1 = FUN_6110958c(piVar2,DAT_6110406c);
        if (iVar1 == 0) {
          iVar1 = 0x11c00000;
        }
        else {
          iVar1 = FUN_6110958c(piVar2,DAT_61104070);
          if (iVar1 == 0) {
            iVar1 = DAT_61104074;
          }
          else {
            iVar1 = FUN_6110958c(piVar2,DAT_61104078);
            if (iVar1 == 0) {
              iVar1 = DAT_6110407c;
            }
            else {
              iVar1 = FUN_6110958c(piVar2,DAT_61104080);
              if (iVar1 != 0) goto LAB_6110404c;
              iVar1 = DAT_61104084;
            }
          }
        }
      }
    }
  }
  *param_1 = iVar1;
LAB_6110404c:
  if (param_2 == -2) {
    *param_1 = DAT_61104088;
  }
  return *param_1 != 0;
}


