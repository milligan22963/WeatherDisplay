$fn=80;

face_width=111.11;
face_depth=60.88;
face_height=3;
lcd_width=84;
lcd_depth=56;
lcd_height=15;
mnt_hole_x=52.25;
mnt_hole_y=26.64;
mnt_hole=1.65;
light_sensor_height=15;
light_board_depth=40;

// Base Part Dimensions
part_width = 3.0;
part_length = 2.0;

// Clearance and Chamfer
clearance = 0.4;       // Adds 0.4mm space to EVERY side
chamfer_sz = 0.4;      // Size of the 45-degree chamfer cut

// Calculated dimensions including clearance on both sides
light_sensor_width = part_width + (clearance * 2);   // 3.8mm
light_sensor_depth = part_length + (clearance * 2); // 2.8mm
fov_sensor_width=5;
fov_sensor_depth=3;
fov_sensor_height=15;

pot_radius=3.5;

module fov_holes() {
    translate([30, 43.5, -1]) {
        cylinder(h=3, r=3, center=true);
    }
    translate([10, 43.5, -1]) {
        cylinder(h=3, r=3, center=true);
    }
}

module light_poles() {
    translate([-24.35, 49.6, -1]) {
        cylinder(h=3, r=1.2, center=true);
    }
    translate([-15.1, 49.6, -1]) {
        cylinder(h=3, r=1.2, center=true);
    }
}

module fov_poles() {
    translate([30, 43.5, -1]) {
        cylinder(h=3, r=1.5, center=true);
    }
    translate([10, 43.5, -1]) {
        cylinder(h=3, r=1.5, center=true);
    }
}

module place_poles() {
    translate([mnt_hole_x + 4, mnt_hole_y, -5]) {
        cylinder(h=10, r=1.5, center=true);
    }
    translate([mnt_hole_x + 4, -mnt_hole_y, -5]) {
        cylinder(h=10, r=1.5, center=true);
    }
    translate([-mnt_hole_x + 4, mnt_hole_y, -5]) {
        cylinder(h=10, r=1.5, center=true);
    }
    translate([-mnt_hole_x + 4, -mnt_hole_y, -5]) {
        cylinder(h=10, r=1.5, center=true);
    }
}

module chamfered_block(w, l, h, c) {
    difference() {
        // Base solid block with clearance factored in
        cube([w, l, h], center=true);
        
        // Chamfer cuts on top edges
        // (Simplified utilizing mathematical minkowski-style cutting or hull)
         translate([0, 0, h/2])
         rotate([0,0,0])
         difference() {
             cube([w+2, l+2, c*2], center=true);
             cube([w-c*2, l-c*2, c*4], center=true);
         }
    }
}

// 3.56 mm Depth x 15.24 mm Width x 10.16 mm Height
module speaker() {
    translate([30, -43, -2]) {
        cube([15,11, 5], center=true);
    translate([0, 0, 2]) {
        cube([12,1, 5], center=true);
    }
    translate([0, 2, 2]) {
        cube([12,1, 5], center=true);
    }
    translate([0, 4, 2]) {
        cube([12,1, 5], center=true);
    }
    translate([0, -2, 2]) {
        cube([12,1, 5], center=true);
    }
    translate([0, -4, 2]) {
        cube([12,1, 5], center=true);
    }
    }
}

module side_snaps() {
    snap_w = 4.8;     // Width for top/bottom tabs (fits 5.2mm cutout)
    snap_t = 0.9;     // Thickness for side tabs (fits 1.2mm cutout)
    total_h = 5.0;    // 3mm faceplate clearance + 2mm engagement depth
    bead = 0.6;       // Retention lip thickness
    
    // ---- LEFT SIDE TABS ----
    // Bead flipped to face OUTWARD (negative X direction)
    for (y = [-30, 0, 30]) {
        translate([-62.35, y, -total_h/2]) {
            union() {
                cube([snap_t, 4.8, total_h], center=true);
                // Outward-facing locking wedge at the tip
                translate([-snap_t/2 - bead/2, 0, -total_h/2 + 0.5])
                    cube([bead, 3.0, 1.0], center=true);
            }
        }
    }
    
    // ---- RIGHT SIDE TABS ----
    // Bead flipped to face OUTWARD (positive X direction)
    for (y = [-30, 0, 30]) {
        translate([62.35, y, -total_h/2]) {
            union() {
                cube([snap_t, 4.8, total_h], center=true);
                // Outward-facing locking wedge at the tip
                translate([snap_t/2 + bead/2, 0, -total_h/2 + 0.5])
                    cube([bead, 3.0, 1.0], center=true);
            }
        }
    }
    
    // ---- TOP TABS ----
    // Bead flipped to face OUTWARD (positive Y direction)
    for (x = [-40, 0, 40]) {
        translate([x, 54.65, -total_h/2]) {
            union() {
                cube([snap_w, snap_t, total_h], center=true);
                // Outward-facing locking wedge at the tip
                translate([0, snap_t/2 + bead/2, -total_h/2 + 0.5])
                    cube([3.0, bead, 1.0], center=true);
            }
        }
    }
    
    // ---- BOTTOM TABS ----
    // Bead flipped to face OUTWARD (negative Y direction)
    for (x = [-40, 0, 40]) {
        translate([x, -54.65, -total_h/2]) {
            union() {
                cube([snap_w, snap_t, total_h], center=true);
                // Outward-facing locking wedge at the tip
                translate([0, -snap_t/2 - bead/2, -total_h/2 + 0.5])
                    cube([3.0, bead, 1.0], center=true);
            }
        }
    }
}


module face_plate() {
    difference() {
        cube([face_width + 15, face_depth + light_board_depth + 10, face_height], center=true);
        cube([lcd_width, lcd_depth, lcd_height], center=true);
        translate([-20,44.5,0]) {
            chamfered_block(light_sensor_width, light_sensor_depth, light_sensor_height, chamfer_sz);
        translate([-7,-11.5,-2]) {
            cube([14.5,19.5,2.5]);
        }
        translate([-1.8,2.5,-2]) {
//            cube([3.75,2.5,5.55]);
            cube([3.75,3.5,3.25]);
        }
        translate([-6.5,-7.5,-2]) {
//            cube([13.5,3.5,5.55]);
            cube([13.5,3.5,3.25]);
        }
        }
        translate([20,44,0]) {
            translate([0,0.8,0]) {
            chamfered_block(fov_sensor_width, fov_sensor_depth, fov_sensor_height, chamfer_sz);
            }
        translate([-9,-8,-2]) {
            cube([18,14,2.5]);
        }
        }
        fov_holes();
        speaker();
     }
    side_snaps();
     place_poles();
     fov_poles();
     light_poles();
}

rotate([0,180,0]) {
    face_plate();
}