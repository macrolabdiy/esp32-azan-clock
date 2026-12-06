// ============================================================
//  ESP32 Azan clock enclosure  (MacroLab DIY)  — License: CC BY-NC 4.0
//  All numbers in mm, measured on the real parts unless marked (calc).
//  Measure YOUR parts too: modules from different sellers can differ.
//  Export one part: set PART below, Render (F6), Export STL.
//  Axes: x = width (right +, seen from the front), z = height,
//        y = depth (0 = front face, + toward the back)
// ============================================================
STAGE = 12;      // build stage shown in the assembly view (12 = everything)
PART  = "all";   // all | front | trim | body | knob | cap | nut | clamp
EXPLODE = 0;     // gap between parts in the assembly view
$fn = 64;

// ---------- overall ----------
W  = 100;  H = 115;  R = W/2;      // arch front
FT = 4;                             // front panel thickness
WT = 2.5;                           // body wall
DIN = 50;                           // inside depth (front panel back -> back wall)
BACK_Y = FT + DIN;                  // back wall inner face (y)
DEPTH = BACK_Y + WT;                // total depth 56.5

// ---------- layout on the front ----------
OC  = 80;              // OLED board centre height
SPZ = 44;              // speaker centre height
CTZ = 36;              // knob / button centre height
POTX = 33;             // pot on the RIGHT
BTNX = -33;            // button on the LEFT

// ---------- helpers ----------
module arch2d(o=0) offset(delta=o) union(){
  translate([-R,0]) square([W, H-R]);
  intersection(){ translate([0,H-R]) circle(r=R, $fn=180); translate([-R,H-R]) square([W,R]); }
}
module xz(y0,y1) rotate([90,0,0]) translate([0,0,-y1]) linear_extrude(y1-y0) children();
module rrect(w,h,r) offset(r=r) square([w-2*r,h-2*r], center=true);

// ============================================================
//  FRONT PANEL
// ============================================================
// OLED (tested fit): pocket 35x23x2, window 35x19, 4 mm lip at the bottom
BT = 33.57/2; gt = BT-6.31; gb = gt-22.27; gc = (gt+gb)/2;
module oled_cuts(){
  translate([0,0,OC]){
    xz(FT-2, FT+1) translate([0,gc]) square([35,23], center=true);                  // glass pocket
    xz(-1, FT+1)   translate([-17.5,gc-11.5+4]) square([35,23-4]);                  // window 35x19
    xz(FT-2, FT+1) translate([-7,gb-2.75]) square([14,2.85]);                       // flex cable
    xz(FT-1.5,FT+1) translate([-6,BT-4.3]) square([12,3.7]);                        // header joints
    for(sx=[-1,1],sz=[-1,1]) xz(0.6, FT+1) translate([sx*30.16/2, sz*28.5/2]) circle(d=1.8); // M2 pilot, blind
  }
}
// Speaker 35.30 x 24.95 x 6.08
module speaker_cuts(){
  translate([0,0,SPZ]){
    xz(FT-1, FT+1) rrect(35.8, 25.5, 4);                                             // seat
    xz(-1, FT) intersection(){                                                        // grille 2.4 @ 3.6
      scale([15,9.5]) circle(r=1, $fn=90);
      for(i=[-5:5], j=[-3:3]) translate([i*3.6 + (j%2)*1.8, j*3.6]) circle(d=2.4, $fn=24);
    }
  }
}
module speaker_holder(){
  translate([0,0,SPZ]) difference(){
    xz(FT, FT+6) difference(){ rrect(35.8+3.2, 25.5+3.2, 5.6); rrect(35.8, 25.5, 4); }
    xz(FT-1, FT+7) translate([0,-14]) square([8,6], center=true);                   // wire notch (bottom)
  }
}
// B10K pot: thread 6.80 -> hole 7.2; tab slot 7.0-8.9 from centre, 3.1 wide, 2.4 deep (tested coupon)
module pot_cuts(){
  translate([POTX,0,CTZ]){
    xz(-1, FT+1) circle(d=7.2);
    xz(FT-2.4, FT+1) translate([-8.9,-1.55]) square([1.9,3.1]);                      // tab points LEFT (pins down)
  }
}
// Mute button 11.94 sq, plunger 3.49 above body. Hole 6.98 (tested). Body pocket from the back.
BTN_POCKET = 1.1;
module button_cuts(){
  translate([BTNX,0,CTZ]){
    xz(-1, FT+1) circle(d=6.98);
    xz(FT-BTN_POCKET, FT+1) square([12.4,12.4], center=true);
  }
}
module button_posts(){
  for(sz=[-10.5,10.5]) translate([BTNX,0,CTZ+sz]) difference(){
    xz(FT, FT+2.8) circle(d=6);
    xz(FT, FT+3) circle(d=1.8);                                                       // M2 pilot
  }
}
// front lip that slides into the body + 2 screw blocks (M3 from under the floor)
module lip(){
  difference(){
    xz(FT, FT+4) difference(){ arch2d(-WT-0.2); arch2d(-WT-1.8); }
    xz(FT-1, FT+5) translate([-R,-1]) square([W, WT+0.2+1]);                         // nothing below floor
  }
  for(sx=[-20,20]) difference(){
    translate([sx-4, FT, WT+0.2]) cube([8, 8, 6]);
    translate([sx, FT+4, WT]) cylinder(d=2.5, h=7);                                   // M3 pilot
  }
}
module front_panel(){
  difference(){
    xz(0, FT) arch2d();
    if(STAGE>=2) oled_cuts();
    if(STAGE>=3) speaker_cuts();
    if(STAGE>=4) pot_cuts();
    if(STAGE>=5) button_cuts();
    if(STAGE>=6) trim_shape();
  }
  if(STAGE>=3) speaker_holder();
  if(STAGE>=5) button_posts();
  if(STAGE>=7) lip();
}
// orange arch trim, inlaid 0.6 mm into the front face
module trim_shape() xz(-0.01, 0.6) difference(){ arch2d(-1.5); arch2d(-3.5); translate([-R,-1]) square([W,6]); }

// ============================================================
//  BODY (walls + back), prints back-down
// ============================================================
// main perfboard 89 x 52.13 on the back wall, USB end at the RIGHT wall, side A at the bottom
PCB_L = 89; PCB_W = 52.13; PCB_X1 = R-WT-0.5; PCB_X0 = PCB_X1-PCB_L; PCB_Z0 = WT+1.5;
STANDOFF = 4;
USB_MID_Z = PCB_Z0 + 12.27;                       // measured: PCB edge to middle of the two USB ports
USB_Y = BACK_Y - (STANDOFF + 20.45 - 3);          // (calc) port centre 20.45 above table, tails ~3
module usb_slot() translate([R-WT-1, USB_Y, USB_MID_Z])
  rotate([0,90,0]) linear_extrude(WT+2) rrect(12.27+10.54+1.2, 8.5, 2);
module pcb_standoffs(){
  for(x=[PCB_X0+5.38, PCB_X1-5.38], z=[PCB_Z0+8.75, PCB_Z0+PCB_W-8.75])
    translate([x,0,z]) difference(){ xz(BACK_Y-STANDOFF, BACK_Y+0.1) circle(d=5.5); xz(BACK_Y-STANDOFF-1, BACK_Y+0.2) circle(d=1.8); }
}
module green_ledge() translate([-30, BACK_Y-8, PCB_Z0+PCB_W+1.5]) cube([60, 8, 2]);
module body(){
  difference(){
    xz(FT, DEPTH) arch2d();
    xz(FT-1, BACK_Y) arch2d(-WT);
    if(STAGE>=9) usb_slot();
    if(STAGE>=9) for(sx=[-20,20]) translate([sx, FT+4, -1]){ cylinder(d=3.4, h=WT+2); cylinder(d1=6.4, d2=3.4, h=1.5); }
  }
  if(STAGE>=10) pcb_standoffs();
  if(STAGE>=10) green_ledge();
}

// ============================================================
//  SMALL PARTS (white)
// ============================================================
module knob(){                // bore 6.2 for a 6 mm pot shaft (tested)
  D=16; Hk=14; CH=0.8; REACH=10.5;
  difference(){
    union(){ cylinder(d1=D-2*CH, d2=D, h=CH); translate([0,0,CH]) cylinder(d=D, h=Hk-CH); }
    for(i=[0:23]) rotate(i*15) translate([D/2+0.15,0,1.5]) cylinder(d=1.2, h=Hk);
    translate([-0.5,1.5,-0.1]) cube([1, D/2-2.5, 0.6]);
    translate([0,0,Hk-2.5]) cylinder(d=12, h=3);
    translate([0,0,Hk-REACH]) cylinder(d=6.2, h=REACH+1);
  }
}
module cap(){                 // socket 3.98 (tested); stem 2.0 so it clears the round base
  difference(){
    union(){ cylinder(d1=8.8, d2=10, h=0.6); translate([0,0,0.6]) cylinder(d=10, h=1.9); translate([0,0,2.5]) cylinder(d=6.6, h=2.0); }
    translate([-3.98/2,-3.98/2,2.5]) cube([3.98,3.98,3]);
  }
}
module nut(){                 // push-on nut for the pot thread (6.80), sits under the knob
  difference(){ cylinder(d=11, h=2); translate([0,0,-1]) cylinder(d=6.5, h=4); translate([0,-0.5,-1]) cube([6,1,4]); }
}
module clamp(){               // presses the button into its pocket, 2x M2
  difference(){ translate([-2,-14.5,0]) cube([4,29,2]); for(z=[-10.5,10.5]) translate([0,z,-1]) cylinder(d=2.4,h=4); }
}

// ============================================================
//  dummies for the assembly view only
// ============================================================
module dummies(){
  color("#1d3b8a") translate([0,FT-2,OC+gc]) cube([34.38,1.9,22.27], center=true);                 // OLED glass
  color("#0b5fa5") translate([0,FT+0.6,OC]) cube([35.63,1.2,33.57], center=true);                    // OLED board
  color("#333") translate([0,FT-1+3.04,SPZ]) cube([35.3,6.08,24.95], center=true);                   // speaker
  color("silver") translate([POTX,FT,CTZ]) rotate([90,0,0]) translate([0,0,-7.64]) cylinder(d=17,h=7.64); // pot can
  color("#222") translate([BTNX,FT-BTN_POCKET+1.95,CTZ]) cube([11.94,3.9,11.94], center=true);       // button
  translate([0,EXPLODE,0]){ color("#111") translate([(PCB_X0+PCB_X1)/2, BACK_Y-STANDOFF-0.5, PCB_Z0+PCB_W/2]) cube([PCB_L,1,PCB_W], center=true);
  color("#222") translate([PCB_X1-28, BACK_Y-STANDOFF-12, PCB_Z0+PCB_W/2-1]) cube([57,20,28.7], center=true);  // ESP stack
  color("#1f8a3a") translate([0, BACK_Y-0.8, PCB_Z0+PCB_W+3.5+20]) cube([60,1.6,40], center=true); }  // green board
}

// ============================================================
module assembly(){
  if(STAGE>=1) color("#1a1a1a") front_panel();
  if(STAGE>=6) color("#FD960F") trim_shape();
  if(STAGE>=8) color("#2b2b2b") translate([0,EXPLODE,0]) body();
  if(STAGE>=11){
    color("white") translate([POTX,-1,CTZ]) rotate([90,0,0]) knob();
    color("white") translate([BTNX,-0.6,CTZ]) rotate([-90,0,0]) translate([0,0,-2.5]) cap();
  }
  if(STAGE>=12) dummies();
}

if(PART=="all")   assembly();
if(PART=="front") rotate([90,0,0]) front_panel();        // front face down on the bed
if(PART=="trim")  rotate([90,0,0]) trim_shape();
if(PART=="body")  translate([0,0,DEPTH]) rotate([-90,0,0]) body();   // back wall on the bed
if(PART=="knob")  knob();
if(PART=="cap")   cap();
if(PART=="nut")   nut();
if(PART=="clamp") clamp();
