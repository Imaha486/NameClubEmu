-- MAME lua (external reference only): trace the main SH-2 for a frame window.
-- usage: TSTART=300 TFRAMES=2 TFILE=out.log mame prc297wi -bios jp5 -debug -debugger none -nodrc -autoboot_script mame_trace_window.lua
local f=0
local S=tonumber(os.getenv("TSTART") or "10")
local N=tonumber(os.getenv("TFRAMES") or "3")
local cpu=os.getenv("TCPU") or "maincpu"
s=emu.add_machine_frame_notifier(function() f=f+1
 local d=manager.machine.debugger
 if f==1 then d:command("go") end
 if f==S then d:command("trace "..os.getenv("TFILE")..","..cpu..",,{tracelog \"%08X %08X %08X %08X %08X \",r0,r1,r2,r3,r15}"); print("trace on at "..f) end
 if f==S+N then d:command("traceoff "..cpu); print("traceoff at "..f) end
end)
