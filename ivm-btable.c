// ivm-btable.c - for run_ivm in ivm.c
// 
// Dispatch by binary search, plain gotos.
//
// #included in run_ivm() with -DUSE_BTABLE.
// 
// Works on any compiler (no labels as values, no switch):
//   84 op ranges, 6-7 compares for any op.
//
// GENERATED from ivm-jtable.c:
// 
//   python3 ivm-tree.py ivm-jtable.c > ivm-btable.c
// 

  if (op & 0x80) goto op_hibit;

  if (op < 'P') {
    if (op < ';') {
      if (op < '*') {
        if (op < '%') {
          if (op < '"') {
            if (op < '!') goto op_sp;
            goto op_bang;
          }
          if (op < '#') goto op_str;
          if (op < '$') goto op_time;
          goto op_dollar;
        }
        if (op < '\'') {
          if (op < '&') goto op_mod;
          goto op_and;
        }
        if (op < '(') goto op_ri;
        if (op < ')') goto op_idxl;
        goto op_idxs;
      }
      if (op < '/') {
        if (op < ',') {
          if (op < '+') goto op_mul;
          goto op_add;
        }
        if (op < '-') goto op_wi;
        if (op < '.') goto op_sub;
        goto op_dot;
      }
      if (op < '8') {
        if (op < '0') goto op_div;
        if (op < '1') goto op_0;
        goto op_17;
      }
      if (op < '9') goto op_8;
      if (op < ':') goto op_9;
      goto op_unk;
    }
    if (op < 'E') {
      if (op < '@') {
        if (op < '=') {
          if (op < '<') goto op_semi;
          goto op_lt;
        }
        if (op < '>') goto op_eq;
        if (op < '?') goto op_gt;
        goto op_not;
      }
      if (op < 'B') {
        if (op < 'A') goto op_at;
        goto op_A;
      }
      if (op < 'C') goto op_B;
      if (op < 'D') goto op_C;
      goto op_unk;
    }
    if (op < 'J') {
      if (op < 'G') {
        if (op < 'F') goto op_E;
        goto op_F;
      }
      if (op < 'H') goto op_G;
      if (op < 'I') goto op_H;
      goto op_I;
    }
    if (op < 'M') {
      if (op < 'K') goto op_J;
      if (op < 'L') goto op_K;
      goto op_L;
    }
    if (op < 'N') goto op_M;
    if (op < 'O') goto op_N;
    goto op_O;
  }
  if (op < 'j') {
    if (op < 'Z') {
      if (op < 'U') {
        if (op < 'R') {
          if (op < 'Q') goto op_P;
          goto op_Q;
        }
        if (op < 'S') goto op_R;
        if (op < 'T') goto op_S;
        goto op_T;
      }
      if (op < 'W') {
        if (op < 'V') goto op_U;
        goto op_V;
      }
      if (op < 'X') goto op_W;
      if (op < 'Y') goto op_X;
      goto op_Y;
    }
    if (op < '_') {
      if (op < 0x5C) {
        if (op < '[') goto op_Z;
        goto op_bidxl;
      }
      if (op < ']') goto op_unk;
      if (op < '^') goto op_bidxs;
      goto op_xor;
    }
    if (op < 'b') {
      if (op < '`') goto op_unk;
      if (op < 'a') goto op_addr;
      goto op_sidxl;
    }
    if (op < 'c') goto op_sidxs;
    if (op < 'e') goto op_unk;
    if (op < 'f') goto op_e;
    if (op < 'g') goto op_f;
    if (op < 'i') goto op_unk;
    goto op_bi;
  }
  if (op < 'u') {
    if (op < 'o') {
      if (op < 'l') {
        if (op < 'k') goto op_bj;
        goto op_k;
      }
      if (op < 'm') goto op_l;
      if (op < 'n') goto op_m;
      goto op_n;
    }
    if (op < 'r') {
      if (op < 'q') goto op_unk;
      goto op_q;
    }
    if (op < 's') goto op_r;
    if (op < 't') goto op_s;
    goto op_t;
  }
  if (op < 'z') {
    if (op < 'w') {
      if (op < 'v') goto op_u;
      goto op_v;
    }
    if (op < 'x') goto op_w;
    if (op < 'y') goto op_x;
    goto op_y;
  }
  if (op < '}') {
    if (op < '{') goto op_z;
    if (op < '|') goto op_shl;
    goto op_or;
  }
  if (op < '~') goto op_shr;
  if (op < 0x7F) goto op_bnot;
  goto op_DEL;
