
undefined4 FUN_6110ad42(int param_1,int param_2)

{
  int iVar1;
  int iVar2;
  
  if (param_2 != 0x20) {
    return 0xffffffff;
  }
  iVar1 = 0;
  do {
    iVar2 = iVar1 + 1;
    FUN_61102c98(iVar1,param_1 + iVar1 * 4);
    iVar1 = iVar2;
  } while (iVar2 != 8);
  return 0;
}


