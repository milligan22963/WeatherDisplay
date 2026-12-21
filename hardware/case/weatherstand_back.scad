$fn=80;

// Inherited Front Plate Outer Footprint Dimensions
face_width = 111.11;
face_depth = 60.88;
light_board_depth = 40;

outer_w = face_width + 15;                       // 126.11mm
outer_d = face_depth + light_board_depth + 10;   // 110.88mm

// Back Enclosure Specs
wall_thickness = 2.0; 
clearance = 0.2;     // Tolerance space for faceplate sliding
case_height = 25.0;  // Cavity depth for components

// Calculate exact inner wall positions
inner_x_boundary = outer_w/2 + clearance; // 63.255mm
inner_y_boundary = outer_d/2 + clearance; // 55.64mm

module inner_snap_cutouts() {
    slot_w = 5.2; 
    slot_h = 2.2;
    slot_d = 1.2; // How deep it cuts into the 2mm wall
    
    // ---- LEFT SIDE WALL INTERNAL CHANNELS ----
    for (y = [-30, 0, 30]) {
        translate([-inner_x_boundary - slot_d/2 + 0.3, y, case_height - 2]) 
            cube([slot_d, slot_w, slot_h], center=true);
    }
    
    // ---- RIGHT SIDE WALL INTERNAL CHANNELS ----
    for (y = [-30, 0, 30]) {
        translate([inner_x_boundary + slot_d/2 - 0.3, y, case_height - 2]) 
            cube([slot_d, slot_w, slot_h], center=true);
    }
    
    // ---- TOP WALL INTERNAL CHANNELS ----
    for (x = [-40, 0, 40]) {
        translate([x, inner_y_boundary + slot_d/2 - 0.3, case_height - 2]) 
            cube([slot_w, slot_d, slot_h], center=true);
    }
    
    // ---- BOTTOM WALL INTERNAL CHANNELS ----
    for (x = [-40, 0, 40]) {
        translate([x, -inner_y_boundary - slot_d/2 + 0.3, case_height - 2]) 
            cube([slot_w, slot_d, slot_h], center=true);
    }
}

module interface_breakouts() {
    // USB-C Power Interface (12mm x 6mm centered on lower-left floor wall)
    translate([-outer_w/2 - 1, -20, 5]) {
        cube([wall_thickness + 4, 12, 6], center=true);
    }
    
    // SD Card Access Door Slot (24mm x 8mm opening)
    translate([outer_w/2 + 1, 15, 6]) {
        cube([wall_thickness + 4, 24, 8], center=true);
    }
}

// Integrated geometric desktop stand to rest at a comfortable 20-degree viewing angle
module integrated_desktop_stand() {
    stand_w = 50;        // Width of the rear kickstand prop
    stand_thick = 3.0;   // Sturdy base wall thickness
    stand_len = 45;      // Length extending down past the case bottom to provide lift
    tilt_angle = 25;     // Tilt back angle for display stability
    
    translate([0, outer_d/4, 0]) {
        rotate([-tilt_angle, 0, 0]) {
            translate([0, 0, -stand_len/2]) {
                difference() {
                    cube([stand_w, stand_thick, stand_len], center=true);
                    // A-frame cutout
                    translate([0, 0, -5])
                        cube([stand_w - 14, stand_thick + 2, stand_len - 10], center=true);
                }
            }
        }
    }
}

module enclosure_back() {
    union() {
        difference() {
            // Main structural box frame
            translate([0, 0, case_height/2]) {
                cube([outer_w + (wall_thickness * 2), outer_d + (wall_thickness * 2), case_height], center=true);
            }
            cube ([50, 50, 5], center=true);
            
            // Component cavity subtraction
            translate([0, 0, case_height/2 + wall_thickness]) {
                cube([face_width + 15, face_depth + 50, case_height + 0.1], center=true);
            }
            
            // Functional openings and snap slots
            inner_snap_cutouts();
            interface_breakouts();
        }
        
        // Add the rigid prop-stand structure onto the exterior floor plate
//        integrated_desktop_stand();
    }
}

// Flip the case over to view the stand and verify everything visually
    enclosure_back();
