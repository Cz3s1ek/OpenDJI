
undefined4 FUN_6110abd8(int param_1,int param_2,int param_3,int param_4)

{
  undefined4 uVar1;
  int iVar2;
  int local_1c;
  
  if (((param_1 != 0) && (param_3 != 0)) && (param_4 != 0)) {
    local_1c = param_4;
    iVar2 = FUN_6110ab08(*(undefined4 *)(param_1 + 0x168),&local_1c,param_3,param_4,param_1,param_2,
                         param_3);
    if (iVar2 == 0) {
      uVar1 = FUN_61101918(DAT_6110ac34,param_3,param_2,param_4,local_1c);
      if (((param_2 != 0) && (param_2 != param_3)) && (*(short *)(param_1 + 0x168) == 0)) {
        FUN_611087a6(param_2,param_3,param_4);
      }
      goto LAB_6110ac2c;
    }
  }
  uVar1 = 0xffffffff;
LAB_6110ac2c:
  return uVar1;
}


