
int FUN_6110b284(int param_1)

{
  int iVar1;
  int iVar2;
  
  iVar2 = 0;
  do {
    iVar1 = DAT_6110b2cc + iVar2;
    if (*(int *)(iVar2 + DAT_6110b2cc) == param_1) goto LAB_6110b294;
    iVar2 = iVar2 + 0x340;
  } while (iVar2 != 0x1a00);
  iVar2 = 0;
  while (iVar1 = DAT_6110b2d4 + iVar2, *(int *)(iVar2 + DAT_6110b2d4) != param_1) {
    iVar2 = iVar2 + 0x40;
    if (iVar2 == 0x200) {
      return 0;
    }
  }
LAB_6110b294:
  if ((*DAT_6110b2d0 == '\0') || (-1 < *(int *)(iVar1 + 8) << 0x1f)) {
    return iVar1;
  }
  return 0;
}


