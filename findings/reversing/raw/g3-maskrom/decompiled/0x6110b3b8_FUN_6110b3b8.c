
int FUN_6110b3b8(int param_1,undefined4 param_2,undefined4 param_3)

{
  undefined4 uVar1;
  int iVar2;
  int iVar3;
  int iVar4;
  undefined4 uVar5;
  int iVar6;
  
  if (param_1 == 0) {
    iVar6 = *DAT_6110b43c;
    iVar3 = DAT_6110b440;
  }
  else {
    if (param_1 != 1) {
      FUN_611070e8(0xffffffff,DAT_6110b44c,param_1);
      return -1;
    }
    iVar6 = *DAT_6110b444;
    iVar3 = DAT_6110b448;
  }
  iVar4 = 0;
  while( true ) {
    if (iVar6 <= iVar4) {
      return 0;
    }
    uVar5 = *(undefined4 *)(iVar3 + 0x14);
    uVar1 = FUN_61109622(uVar5);
    iVar2 = FUN_6110ad30(param_2,param_3,uVar5,uVar1,iVar3 + 0x10,4,iVar3,0x10);
    iVar3 = iVar3 + 0x18;
    if (iVar2 != 0) break;
    iVar4 = iVar4 + 1;
  }
  FUN_611070e8(0xffffffff,DAT_6110b450,iVar2);
  return iVar2;
}


