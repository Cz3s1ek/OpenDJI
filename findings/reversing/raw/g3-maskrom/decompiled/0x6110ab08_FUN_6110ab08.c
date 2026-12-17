
undefined4 FUN_6110ab08(uint param_1,undefined4 *param_2)

{
  undefined4 uVar1;
  
  if (param_1 == 0x1280) {
    uVar1 = 3;
  }
  else if (param_1 < 0x1281) {
    if (param_1 == 0x1080) {
      uVar1 = 1;
    }
    else {
      if (param_1 != 0x1180) {
        return 0xffffffff;
      }
      uVar1 = 4;
    }
  }
  else {
    if (param_1 == 0x11000000) {
      *param_2 = 0;
      return 0;
    }
    if (param_1 != DAT_6110ab48) {
      return 0xffffffff;
    }
    uVar1 = 2;
  }
  *param_2 = uVar1;
  return 0;
}


