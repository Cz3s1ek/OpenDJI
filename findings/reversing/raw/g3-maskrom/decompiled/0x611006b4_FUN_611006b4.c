/* FUN_611006b4 @ 0x611006b4 (string se_get_image_root_enc_key) */

int FUN_611006b4(void)

{
  char cVar1;
  undefined4 *puVar2;
  uint uVar3;
  int iVar4;
  undefined4 *puVar5;
  int iVar6;
  char *pcVar7;
  undefined1 *puVar8;
  undefined4 uVar9;
  undefined4 uVar10;
  undefined4 local_a04;
  undefined1 auStack_a00 [16];
  undefined1 auStack_9f0 [16];
  undefined1 auStack_9e0 [16];
  undefined1 auStack_9d0 [7];
  undefined1 auStack_9c9 [9];
  undefined4 local_9c0 [4];
  undefined4 local_9b0 [4];
  undefined4 local_9a0 [4];
  undefined1 auStack_990 [16];
  undefined1 auStack_980 [32];
  undefined1 auStack_960 [32];
  char acStack_940 [48];
  undefined1 local_910 [8];
  undefined1 auStack_908 [24];
  undefined1 auStack_8f0 [24];
  undefined1 auStack_8d8 [40];
  undefined1 auStack_8b0 [132];
  undefined1 auStack_82c [1024];
  undefined1 auStack_42c [4];
  undefined4 local_428;
  undefined4 local_424;
  char local_420;
  undefined2 local_41c;
  undefined2 local_41a;
  undefined1 auStack_418 [32];
  undefined2 local_3f8;
  undefined1 auStack_3f6 [800];
  undefined2 local_d6;
  undefined1 auStack_d4 [32];
  undefined2 local_b4;
  undefined1 auStack_b2 [32];
  undefined2 local_92;
  undefined1 auStack_90 [32];
  undefined2 local_70;
  undefined1 auStack_6e [32];
  undefined2 local_4e;
  undefined1 auStack_4c [32];
  undefined2 local_2c;
  undefined1 local_2a;
  
  puVar2 = DAT_61100950;
  puVar5 = DAT_61100950 + 1;
  local_a04 = *DAT_61100950;
  FUN_61108834(auStack_9f0,0,0x10);
  FUN_61108834(auStack_9e0,0,0x10);
  FUN_61108834(auStack_980,0,0x20);
  FUN_61108834(auStack_82c,0,0x400);
  local_9c0[0] = *puVar5;
  local_9c0[1] = puVar2[2];
  local_9c0[2] = puVar2[3];
  local_9c0[3] = puVar2[4];
  local_9b0[0] = puVar2[5];
  local_9b0[1] = puVar2[6];
  local_9b0[2] = puVar2[7];
  local_9b0[3] = puVar2[8];
  local_9a0[0] = puVar2[9];
  local_9a0[1] = puVar2[10];
  local_9a0[2] = puVar2[0xb];
  local_9a0[3] = puVar2[0xc];
  FUN_61108834(auStack_42c,0,0x404);
  FUN_611087a6(auStack_42c,&local_a04,4);
  uVar3 = FUN_611036c4();
  if (uVar3 == 0xf3) {
    uVar9 = DAT_61100954;
    goto LAB_61100932;
  }
  local_420 = (char)uVar3 + (char)(uVar3 / 0xf0) * '\x10';
  iVar6 = 0;
  do {
    iVar4 = FUN_61102c98(iVar6 + 0x35,auStack_9d0 + iVar6 * 4);
    if (iVar4 != 0) goto LAB_6110075e;
    iVar6 = iVar6 + 1;
  } while (iVar6 != 4);
  local_41a = 9;
  FUN_611087a6(auStack_418,auStack_9c9);
  if (uVar3 - 0xf1 < 2) {
    iVar4 = FUN_6110ad42();
    iVar6 = 0;
    if (iVar4 != 0) {
      uVar9 = DAT_6110095c;
      goto LAB_611008e4;
    }
    do {
      iVar4 = FUN_61102c98(iVar6 + 0x14,auStack_a00 + iVar6 * 4);
      if (iVar4 != 0) goto LAB_6110075e;
      iVar6 = iVar6 + 1;
    } while (iVar6 != 4);
    uVar3 = FUN_61109622(DAT_61100960);
    if (uVar3 < 0x21) {
      FUN_611087a6(acStack_940,DAT_61100960,uVar3);
      cVar1 = (char)uVar3;
      for (; uVar3 != 0x20; uVar3 = uVar3 + 1) {
        acStack_940[uVar3] = ' ' - cVar1;
      }
LAB_6110080e:
      FUN_61108834(auStack_990,0,0x10);
      iVar6 = FUN_61109750(auStack_a00,0x80,acStack_940 + 0x20);
      if (-1 < iVar6) {
        FUN_6110a09c(acStack_940,auStack_960,0x20,acStack_940 + 0x20,auStack_990,1);
        FUN_611087a6(auStack_9e0,auStack_960,0x10);
        local_d6 = 0x10;
        FUN_611087a6(auStack_d4,auStack_9e0,0x10);
        iVar6 = FUN_6110ad08(auStack_9f0,0x10);
        if (iVar6 != 0) {
          uVar9 = DAT_61100970;
          goto LAB_611009de;
        }
        pcVar7 = acStack_940 + 0x20;
        iVar6 = 0;
        do {
          uVar10 = local_9b0[iVar6];
          uVar9 = local_9a0[iVar6];
          iVar4 = iVar6 * 0x18;
          iVar6 = iVar6 + 1;
          FUN_61108834(acStack_940 + iVar4 + 0x20,0,0x18);
          *(undefined4 *)(pcVar7 + 0x10) = uVar10;
          *(undefined4 *)(pcVar7 + 0x14) = uVar9;
          pcVar7 = pcVar7 + 0x18;
        } while (iVar6 != 4);
        goto LAB_611008c2;
      }
      FUN_611070e8(0xffffffff,DAT_61100968);
      FUN_611070e8(0xffffffff,DAT_6110096c,0x80);
      iVar6 = -2;
    }
    else {
      iVar6 = FUN_6110ac88(acStack_940,0,DAT_61100960,uVar3,0x11000000,0,0,0);
      if (iVar6 == 0) goto LAB_6110080e;
      FUN_611070e8(0xffffffff,DAT_61100964);
      iVar6 = -1;
    }
    uVar9 = DAT_61100974;
  }
  else {
    iVar4 = FUN_6110b59c(auStack_980,0x20);
    if (iVar4 != 0) {
      uVar9 = DAT_6110097c;
LAB_611008e4:
      FUN_611070e8(0xffffffff,uVar9,iVar4);
      return iVar4;
    }
    iVar6 = FUN_6110b5b8(auStack_9f0,0x10);
    if (iVar6 != 0) {
      uVar9 = DAT_61100980;
      goto LAB_611009de;
    }
    iVar6 = 0;
    pcVar7 = acStack_940 + 0x20;
    do {
      uVar10 = local_9c0[iVar6];
      uVar9 = local_9a0[iVar6];
      iVar4 = iVar6 * 0x18;
      iVar6 = iVar6 + 1;
      FUN_61108834(acStack_940 + 0x20 + iVar4,0,0x18);
      *(undefined4 *)(pcVar7 + 0x10) = uVar10;
      *(undefined4 *)(pcVar7 + 0x14) = uVar9;
      pcVar7 = pcVar7 + 0x18;
    } while (iVar6 != 4);
LAB_611008c2:
    iVar6 = FUN_611079c8(auStack_82c,0x400);
    if (iVar6 != 0) {
      uVar9 = DAT_61100978;
LAB_61100932:
      FUN_611070e8(0xffffffff,uVar9);
      return -1;
    }
    iVar6 = FUN_6110ad68(auStack_82c,800,auStack_980);
    if (iVar6 == 0) {
      FUN_611087a6(auStack_3f6,auStack_82c,800);
      local_3f8 = 800;
      puVar8 = local_910;
      while( true ) {
        uVar10 = *(undefined4 *)(puVar8 + 4);
        uVar9 = FUN_61109622(uVar10);
        iVar6 = FUN_6110ad30(auStack_9f0,0x10,uVar10,uVar9,puVar8,4,puVar8 + -0x10,0x10);
        if (iVar6 != 0) break;
        puVar8 = puVar8 + 0x18;
        if (puVar8 == auStack_8b0) {
          FUN_611087a6(auStack_b2,acStack_940 + 0x20,0x10);
          local_b4 = 0x10;
          FUN_611087a6(auStack_90,auStack_908,0x10);
          local_92 = 0x10;
          FUN_611087a6(auStack_6e,auStack_8f0,0x10);
          local_70 = 0x10;
          FUN_611087a6(auStack_4c,auStack_8d8,0x10);
          local_4e = 0x10;
          local_2c = *DAT_61100ac4;
          local_2a = FUN_611017e0();
          local_41c = 6;
          local_424 = 0x404;
          local_428 = FUN_611025f4(0,&local_424,0x3fc);
          FUN_611087a6(DAT_61100ac8,auStack_42c,0x404);
          FUN_61108834(auStack_a00,0,0x10);
          FUN_61108834(auStack_9f0,0,0x10);
          FUN_61108834(auStack_9e0,0,0x10);
          FUN_61108834(auStack_82c,0,0x400);
          FUN_61108834(auStack_980,0,0x20);
          FUN_61108834(auStack_42c,0,0x404);
          FUN_61100624();
          return 0;
        }
      }
      uVar9 = DAT_61100ac0;
    }
    else {
      uVar9 = DAT_61100984;
    }
  }
LAB_611009de:
  FUN_611070e8(0xffffffff,uVar9,iVar6);
  return -1;
LAB_6110075e:
  uVar9 = DAT_61100958;
  goto LAB_61100932;
}


