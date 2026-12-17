
int FUN_61102e50(uint param_1,undefined4 *param_2)

{
  uint *puVar1;
  undefined4 uVar2;
  int iVar3;
  
  puVar1 = DAT_61102e94;
  if (*DAT_61102e90 == '\0') {
    if ((0x3f < param_1) || (param_2 == (undefined4 *)0x0)) {
      return -1;
    }
    *DAT_61102e94 = param_1;
    uVar2 = DAT_61102e98;
    puVar1[-2] = puVar1[-2] | 4;
    iVar3 = FUN_61102cb8(uVar2,2,2);
    if (iVar3 == 0) {
      *param_2 = *DAT_61102e9c;
      return 0;
    }
  }
  else {
    iVar3 = 0;
  }
  return iVar3;
}


