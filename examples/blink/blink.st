PROGRAM Blink
  VAR
    lamp AT %QX0.0 : BOOL;
    scans AT %QW0 : UINT;
    t : TON;
  END_VAR
  t(IN := NOT t.Q, PT := T#500ms);
  IF t.Q THEN
    lamp := NOT lamp;
  END_IF;
  scans := scans + 1;
END_PROGRAM

CONFIGURATION Config0
  RESOURCE Res0 ON PLC
    TASK Main(INTERVAL := T#10ms, PRIORITY := 0);
    PROGRAM Inst0 WITH Main : Blink;
  END_RESOURCE
END_CONFIGURATION
