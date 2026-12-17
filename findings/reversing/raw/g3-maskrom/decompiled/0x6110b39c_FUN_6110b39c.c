
int * FUN_6110b39c(undefined4 param_1,undefined4 *param_2)

{
  int *piVar1;
  
  piVar1 = (int *)FUN_6110b284();
  if (piVar1 != (int *)0x0) {
    if (*piVar1 == 0) {
      piVar1 = (int *)0x0;
    }
    else if (param_2 != (undefined4 *)0x0) {
      *param_2 = piVar1 + 8;
      return piVar1;
    }
  }
  return piVar1;
}


