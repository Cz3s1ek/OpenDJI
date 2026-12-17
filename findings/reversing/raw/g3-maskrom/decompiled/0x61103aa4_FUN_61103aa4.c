/* FUN_61103aa4 @ 0x61103aa4 (string read context head from) */

undefined4 FUN_61103aa4(int *param_1,undefined4 param_2,int param_3)

{
  int iVar1;
  int iVar2;
  undefined4 uVar3;
  uint uVar4;
  int iVar5;
  uint uVar6;
  
  iVar1 = FUN_61104150(param_1,param_1[1],param_2);
  if (iVar1 == -1) {
    return 0xfffffff4;
  }
  iVar5 = *param_1;
  if (iVar5 == 0) {
    return 0xfffffff3;
  }
  FUN_61108834(iVar5,0,0x200);
  iVar2 = FUN_61104388(iVar1,iVar1 >> 0x1f,iVar5,0x200);
  if (iVar2 != 0) {
    uVar4 = 0x200;
    uVar3 = DAT_61103bdc;
LAB_61103b54:
    FUN_611070e8(1,uVar3,iVar1,uVar4);
    return 0xfffffff1;
  }
  FUN_611087a6(param_3,iVar5,0x24);
  iVar2 = FUN_61103a48(param_3);
  if (iVar2 == 0) {
    uVar3 = DAT_61103be0;
LAB_61103b16:
    FUN_611070e8(1,uVar3);
    return 0xfffffff5;
  }
  iVar2 = *(int *)(param_3 + 0x1c) + *(int *)(param_3 + 0xc);
  if (iVar2 == 0) {
    uVar3 = DAT_61103be4;
    goto LAB_61103b16;
  }
  uVar4 = iVar2 + 0x1ffU & 0xfffffe00;
  iVar2 = FUN_6110408c(param_1,uVar4,param_2);
  if (iVar2 != 0) {
    return 0xfffffffb;
  }
  iVar2 = FUN_61104388(iVar1,iVar1 >> 0x1f,iVar5,uVar4);
  if (iVar2 != 0) {
    uVar3 = DAT_61103be8;
    goto LAB_61103b54;
  }
  FUN_61103fd6();
  if (*(int *)(iVar5 + 0xc) == 0x24) {
    uVar4 = iVar5 + 0x24;
    iVar1 = FUN_611025f4(0,uVar4,*(undefined4 *)(iVar5 + 0x1c));
    if (iVar1 == *(int *)(iVar5 + 0x20)) {
      uVar6 = uVar4 + *(int *)(iVar5 + 0x1c);
      iVar1 = 0;
      for (; uVar4 < uVar6; uVar4 = uVar4 + iVar2) {
        iVar2 = FUN_61103a90(uVar4);
        iVar1 = iVar1 + 1;
      }
      if ((uVar4 == uVar6) && (iVar1 == *(int *)(iVar5 + 0x18))) {
        FUN_61103fd4();
        return 0;
      }
      goto LAB_61103bc4;
    }
    uVar3 = DAT_61103bf0;
  }
  else {
    uVar3 = DAT_61103bec;
  }
  FUN_611070e8(1,uVar3);
LAB_61103bc4:
  FUN_61103fd4();
  return 0xfffffff2;
}


