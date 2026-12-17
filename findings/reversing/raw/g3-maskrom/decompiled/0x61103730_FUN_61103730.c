/* FUN_61103730 @ 0x61103730 (string keymgr_get_rom_pubkeyhash) */

int FUN_61103730(int param_1)

{
  int iVar1;
  undefined4 uVar2;
  undefined4 local_1c;
  undefined1 auStack_18 [16];
  
  local_1c = 0;
  if (*DAT_61103874 == 1) {
    FUN_611070e8(1,DAT_61103878);
    return 0;
  }
  *DAT_61103874 = 1;
  if (param_1 == 0) {
    FUN_611070e8(0xffffffff,DAT_6110387c);
    return -1;
  }
  *DAT_61103880 = param_1;
  FUN_6110b2d8();
  iVar1 = FUN_6110018c();
  if (iVar1 == 0) {
    *DAT_61103890 = 0;
    goto LAB_611037d2;
  }
  iVar1 = FUN_6110acf4(&local_1c);
  if (iVar1 != 0) {
    uVar2 = DAT_61103884;
    goto LAB_61103844;
  }
  switch(local_1c) {
  case 0:
    FUN_611070e8(1,DAT_61103888);
    iVar1 = 1;
    break;
  case 1:
    uVar2 = DAT_6110388c;
    goto LAB_611037a0;
  default:
    FUN_611070e8(0xffffffff,DAT_6110389c);
    return -1;
  case 3:
    uVar2 = DAT_61103894;
LAB_611037a0:
    FUN_611070e8(1,uVar2);
    iVar1 = 2;
    break;
  case 7:
    FUN_611070e8(1,DAT_61103898);
    iVar1 = 0;
  }
  *DAT_61103890 = iVar1;
LAB_611037d2:
  if (*DAT_61103890 == 2) {
    iVar1 = FUN_6110ad42(DAT_611038a0,0x20);
    if (iVar1 != 0) {
      uVar2 = DAT_611038a4;
      goto LAB_61103844;
    }
    iVar1 = FUN_6110ad08(auStack_18,0x10);
    if (iVar1 != 0) {
      uVar2 = DAT_611038a8;
      goto LAB_61103844;
    }
    uVar2 = 1;
  }
  else {
    if (*DAT_61103890 != 1) goto LAB_6110384e;
    iVar1 = FUN_6110b59c(DAT_611038a0,0x20);
    if (iVar1 != 0) {
      uVar2 = DAT_611038ac;
      goto LAB_61103844;
    }
    iVar1 = FUN_6110b5b8(auStack_18,0x10);
    uVar2 = 0;
    if (iVar1 != 0) {
      uVar2 = DAT_611038b0;
      goto LAB_61103844;
    }
  }
  iVar1 = FUN_6110b3b8(uVar2,auStack_18,0x10);
  if (iVar1 == 0) {
LAB_6110384e:
    iVar1 = FUN_61103a00();
    if (iVar1 != 0) {
      FUN_611070e8(0xffffffff,DAT_611038b8);
    }
    iVar1 = FUN_61103a10();
    if (iVar1 == 0) {
      return 0;
    }
    FUN_611070e8(0xffffffff,DAT_611038b8);
    return 0;
  }
  uVar2 = DAT_611038b4;
LAB_61103844:
  FUN_611070e8(0xffffffff,uVar2,iVar1);
  return iVar1;
}


