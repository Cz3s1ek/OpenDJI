
void FUN_6110186e(int param_1,undefined4 *param_2,undefined4 *param_3,int param_4,int param_5)

{
  uint uVar1;
  
  *(undefined4 *)(param_1 + 0x1000) = 0xf;
  *(undefined4 *)(param_1 + 0x1000) = 0;
  *(uint *)(param_1 + 0x1004) = *(uint *)(param_1 + 0x1004) & 0xfffffffe;
  *(undefined4 *)(param_1 + 0x104c) = 0x3fff;
  if (param_5 == 0) {
    *(undefined4 *)(param_1 + 0x101c) = 0x20;
    return;
  }
  if (param_5 == 1) {
    uVar1 = param_4 << 1 | 8;
  }
  else if (param_5 == 2) {
    uVar1 = param_4 << 1 | 0x68;
  }
  else {
    if (param_5 == 3) {
      *(int *)(param_1 + 0x101c) = param_4 << 1;
      *(undefined4 *)(param_1 + 0x800) = *param_2;
      *(undefined4 *)(param_1 + 0x804) = param_2[1];
      *(undefined4 *)(param_1 + 0x808) = param_2[2];
      *(undefined4 *)(param_1 + 0x80c) = param_2[3];
      return;
    }
    if (param_5 != 4) {
      return;
    }
    uVar1 = param_4 << 1 | 4;
  }
  *(uint *)(param_1 + 0x101c) = uVar1;
  *(undefined4 *)(param_1 + 0x800) = *param_2;
  *(undefined4 *)(param_1 + 0x804) = param_2[1];
  *(undefined4 *)(param_1 + 0x808) = param_2[2];
  *(undefined4 *)(param_1 + 0x80c) = param_2[3];
  *(undefined4 *)(param_1 + 0x1008) = *param_3;
  *(undefined4 *)(param_1 + 0x100c) = param_3[1];
  *(undefined4 *)(param_1 + 0x1010) = param_3[2];
  *(undefined4 *)(param_1 + 0x1014) = param_3[3];
  return;
}


