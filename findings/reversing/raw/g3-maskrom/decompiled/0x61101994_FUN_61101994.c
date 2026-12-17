
undefined4 FUN_61101994(int param_1,int param_2)

{
  int iVar1;
  undefined4 *puVar2;
  undefined4 *puVar3;
  undefined4 uVar4;
  
  if (param_2 != 0) {
    iVar1 = *(int *)(param_1 + 0x1048);
    while (-1 < iVar1 << 0x17) {
      iVar1 = *(int *)(param_1 + 0x1048);
    }
    puVar2 = (undefined4 *)(param_1 + 0x1020);
    do {
      uVar4 = *puVar2;
      puVar3 = (undefined4 *)((int)puVar2 + (param_2 - param_1) + -0x1020);
      puVar2 = puVar2 + 1;
      *puVar3 = uVar4;
    } while (puVar2 != (undefined4 *)(param_1 + 0x1040));
  }
  *(undefined4 *)(param_1 + 0x104c) = 0x3fff;
  *(uint *)(param_1 + 0x1004) = *(uint *)(param_1 + 0x1004) & 0xfffffffe;
  return 0;
}


