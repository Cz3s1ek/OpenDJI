
undefined4 FUN_6110ab4c(int param_1,undefined4 param_2,int param_3,int param_4,char param_5)

{
  int iVar1;
  undefined4 local_24 [2];
  
  if ((param_1 != 0) && (param_5 == '\0')) {
    FUN_61108834(param_1,0,0x1b8);
    if (param_3 != 0) {
      FUN_611087a6(param_1 + 0x16c,param_3,0x10);
    }
    if (param_4 != 0) {
      FUN_611087a6(param_1 + 0x18c,param_4,0x10);
    }
    *(undefined4 *)(param_1 + 0x168) = param_2;
    iVar1 = FUN_6110ab08(param_2,local_24);
    if (iVar1 == 0) {
      FUN_6110186e(DAT_6110abc4,param_1 + 0x16c,param_1 + 0x18c,1,local_24[0]);
      return 0;
    }
  }
  return 0xffffffff;
}


