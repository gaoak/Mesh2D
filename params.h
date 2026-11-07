#ifndef LSHAPE_PARAMS_H
#define LSHAPE_PARAMS_H

// All lengths are in metres. findNlayers determines the actual total thickness.
const double first_height = 0.003;
const double target_thickness = 0.02;
const double growth_ratio = 1.6;
const double tangential_size = 0.05;
const double max_height = tangential_size;
const double tolerance = 1.e-10;
// Independent inlet/outlet layers; findNlayers determines their layer count.
const double opening_first_height = 0.01;
const double opening_growth_ratio = 1.6;
const double opening_target_thickness = 0.1;
const double core_size = 0.06;

#endif
