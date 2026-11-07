#ifndef LSHAPE_PARAMS_H
#define LSHAPE_PARAMS_H

// All lengths are in metres. findNlayers determines the actual total thickness.
const double first_height = 0.003;
const double target_thickness = 0.01;
const double growth_ratio = 1.2;
const double tangential_size = 0.03;
const double max_height = tangential_size;
const double tolerance = 1.e-10;
const int opening_layers = 3; // Ordinary columns into the domain, not wall layers.
const double core_size = 0.1;

#endif
