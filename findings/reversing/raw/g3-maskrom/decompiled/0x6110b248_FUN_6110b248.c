/* FUN_6110b248 @ 0x6110b248 (string mem addr ... invalid) */

undefined4 FUN_6110b248(uint param_1,uint param_2,uint *param_3,undefined4 param_4)

{
  uint *puVar1;
  
  if (param_1 <= param_2) {
    while( true ) {
      puVar1 = param_3;
      if (*puVar1 == 0) break;
      param_3 = puVar1 + 2;
      if ((*puVar1 <= param_1) && (param_2 <= puVar1[1])) {
        return 0;
      }
    }
    FUN_611070e8(0xffffffff,DAT_6110b280,param_1,param_2,param_4);
  }
  return 1;
}


