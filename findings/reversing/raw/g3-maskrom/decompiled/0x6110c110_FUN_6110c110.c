
int FUN_6110c110(int *param_1,uint param_2)

{
  int *piVar1;
  int iVar2;
  int local_14 [2];
  
  local_14[0] = 0;
  if (((param_1 == (int *)0x0) || (param_2 == 0)) || (((uint)param_1 & 3) != 0)) {
                    /* WARNING: Subroutine does not return */
    FUN_61107094();
  }
  iVar2 = 0;
  for (piVar1 = param_1; 3 < (int)param_1 + (param_2 - (int)piVar1); piVar1 = piVar1 + 1) {
    iVar2 = iVar2 + *piVar1;
  }
  if ((param_2 & 3) != 0) {
    FUN_611087a6(local_14,(param_2 & 0xfffffffc) + (int)param_1);
    iVar2 = iVar2 + local_14[0];
  }
  return iVar2;
}


