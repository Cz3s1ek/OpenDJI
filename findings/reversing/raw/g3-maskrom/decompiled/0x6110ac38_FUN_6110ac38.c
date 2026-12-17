
undefined4 FUN_6110ac38(int param_1,int param_2)

{
  undefined4 uVar1;
  undefined1 auStack_30 [36];
  
  if (param_1 == 0) {
    uVar1 = 0xffffffff;
  }
  else {
    if ((*(uint *)(param_1 + 0x168) != 0x11000000) &&
       ((*(uint *)(param_1 + 0x168) & 0xfffffeff) != DAT_6110ac84)) {
      uVar1 = FUN_61101994(DAT_6110ac80,0);
      return uVar1;
    }
    uVar1 = FUN_61101994(DAT_6110ac80,auStack_30);
    if (param_2 != 0) {
      FUN_611087a6(param_2,auStack_30,0x20);
    }
  }
  return uVar1;
}


