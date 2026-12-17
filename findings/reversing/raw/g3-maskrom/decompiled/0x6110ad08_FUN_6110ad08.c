
undefined4 FUN_6110ad08(int param_1,int param_2)

{
  int iVar1;
  
  if (param_2 != 0x10) {
    return 0xffffffff;
  }
  iVar1 = 8;
  while( true ) {
    FUN_61102c98(iVar1,param_1);
    param_1 = param_1 + 4;
    if (iVar1 + 1 == 0xc) break;
    iVar1 = iVar1 + 1;
  }
  return 0;
}


