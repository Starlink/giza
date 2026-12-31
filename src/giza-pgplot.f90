!-----------------------------------------------------------------------
!  giza - a scientific plotting library built on cairo
!
!  Copyright (c) 2010      James Wetter and Daniel Price
!  Copyright (c) 2010-2012 Daniel Price
!
!  This library is free software; and you are welcome to redistribute
!  it under the terms of the GNU Lesser General Public License
!  (LGPL, see COPYING.LESSER file for details) and the provision that
!   this notice remains intact. If you modify this file, please
!   note section 2 of the LGPLv3 states that:
!
!    a) The work must carry prominent notices stating that you modified
!    it, and giving a relevant date.
!
!  This software is distributed "AS IS", with ABSOLUTELY NO WARRANTY.
!  See the LGPL for specific language governing rights and limitations.
!
!  The Original code is the giza plotting library.
!
!  Contributor(s):
!       James Wetter <wetter.j@gmail.com>
!       Daniel Price <daniel.price@monash.edu> (main contact)
!
!-----------------------------------------------------------------------
!---------------------------------------------------------
!  This file can be used to build a PGPLOT-compatible
!  interface to giza (implements the full public API
!  for PGPLOT), so old PGPLOT-based programs do not need
!  to be recompiled to use giza.
!
!  We have implemented the last public version of PGPLOT
!  as available from the PGPLOT web page.
!---------------------------------------------------------

!------------------------------------------------------------------------
! This is a utility module containing routines for converting
! various things from giza-style to pgplot-style where necessary
!------------------------------------------------------------------------
module gizapgplot
 implicit none

 interface
    ! 0 if PGIMAG and PGGRAY draw nothing since (i2,j2) is not in the array
    integer(kind=c_int) function is_in_array(idim,jdim,i2,j2) bind(C, name="_giza_is_in_array")
      use, intrinsic :: iso_c_binding, only:c_int
      integer(kind=c_int), value, intent(in) :: idim,jdim,i2,j2
    end function is_in_array
 end interface

contains
!------------------------------------------------------------
! Function to convert PGPLOT units value to giza units value
!------------------------------------------------------------
 integer function units_giza(pgplotunits)
  use giza, only:giza_units_normalized,giza_units_inches, &
                 giza_units_mm,giza_units_world,giza_units_pixels
  implicit none
  integer, intent(in) :: pgplotunits

  select case(pgplotunits)
  case(0)
     units_giza = giza_units_normalized
  case(1)
     units_giza = giza_units_inches
  case(2)
     units_giza = giza_units_mm
  case(3)
     units_giza = giza_units_pixels
  case(4)
     units_giza = giza_units_world
  case default  ! giza will give an error
     units_giza = pgplotunits
  end select

 end function units_giza

!----------------------------------------------------------------
! Routine to convert PGPLOT "trans" array to giza "affine" array,
! for routines where element (1,1) is at (0.5,0.5)
!----------------------------------------------------------------
 subroutine convert_tr_to_affine(tr,affine)
  implicit none
  real, dimension(6), intent(in)  :: tr
  real, dimension(6), intent(out) :: affine

  affine(1) = TR(2)
  affine(2) = TR(5)
  affine(3) = TR(3)
  affine(4) = TR(6)
  affine(5) = TR(1) + 0.5 * (TR(2) + TR(3))
  affine(6) = TR(4) + 0.5 * (TR(5) + TR(6))

 end subroutine convert_tr_to_affine

!----------------------------------------------------------------
! The same for an image of the elements from (I1,J1) onwards.
! In giza_render, that element goes from 0 to 1 in each direction
!----------------------------------------------------------------
 subroutine convert_tr_to_image_affine(tr,i1,j1,affine)
  implicit none
  real, dimension(6), intent(in)  :: tr
  integer,            intent(in)  :: i1, j1
  real, dimension(6), intent(out) :: affine

  affine(1) = TR(2)
  affine(2) = TR(5)
  affine(3) = TR(3)
  affine(4) = TR(6)
  affine(5) = TR(1) + TR(2)*(I1 - 0.5) + TR(3)*(J1 - 0.5)
  affine(6) = TR(4) + TR(5)*(I1 - 0.5) + TR(6)*(J1 - 0.5)

 end subroutine convert_tr_to_image_affine

end module gizapgplot

!------------------------------------------------------------------------
! Module: PGARRO -- draw an arrow
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGARRO (X1, Y1, X2, Y2)
 use giza, only:giza_arrow
 implicit none
 real, intent(in) :: X1, Y1, X2, Y2

 call giza_arrow(X1, Y1, X2, Y2)

end subroutine pgarro

!------------------------------------------------------------------------
! Module: PGASK -- control new page prompting
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGASK (FLAG)
 use giza, only:giza_start_prompting, giza_stop_prompting
 implicit none
 logical, intent(in) :: FLAG

 if (FLAG) then
   call giza_start_prompting
 else
   call giza_stop_prompting
 end if

end subroutine PGASK

!------------------------------------------------------------------------
! Module: PGAXIS -- draw an axis
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGAXIS (OPT, X1, Y1, X2, Y2, V1, V2, STEP, NSUB, DMAJL, DMAJR, FMIN, DISP, ORIENT)
 use giza, only:giza_axis
 implicit none
 character*(*), intent(in) :: OPT
 real, intent(in) :: X1, Y1, X2, Y2, V1, V2, STEP, DMAJL, DMAJR, FMIN, DISP
 real, intent(in) :: ORIENT
 integer, intent(in) :: NSUB

 call giza_axis(OPT//'TS', X1, Y1, X2, Y2, V1, V2, STEP, NSUB, DMAJL, DMAJR, FMIN, DISP, ORIENT)

end subroutine PGAXIS

!------------------------------------------------------------------------
! Module: PGBAND -- read cursor position, with anchor
! Status: IMPLEMENTED
!------------------------------------------------------------------------
integer function PGBAND (MODE, POSN, XREF, YREF, X, Y, CH)
 use, intrinsic :: iso_c_binding, only:c_char, c_float, c_int
 implicit none
 integer, intent(in) :: MODE, POSN
 real, intent(in)    :: XREF, YREF
 real, intent(inout) :: X, Y
 character*(*), intent(out) :: CH
 character(kind=c_char) :: key

 interface
    integer(c_int) function read_band(mode, posn, xref, yref, x, y, ch) &
       bind(C, name="_giza_read_pgplot_band")
     import
     integer(c_int), value, intent(in) :: mode, posn
     real(c_float), value, intent(in)  :: xref, yref
     real(c_float), intent(inout)      :: x, y
     character(kind=c_char), intent(out) :: ch
    end function read_band
 end interface

 PGBAND = read_band(MODE, POSN, XREF, YREF, X, Y, key)
 CH = key

end function PGBAND

!------------------------------------------------------------------------
! Module: PGBBUF -- begin batch of output (buffer)
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGBBUF
 implicit none

 interface
    subroutine begin_batch() bind(C, name="_giza_begin_batch")
    end subroutine begin_batch
 end interface

 call begin_batch()

end subroutine PGBBUF

!------------------------------------------------------------------------
! Module: PGBEG -- open a graphics device
! Status: IMPLEMENTED
!------------------------------------------------------------------------
integer function PGBEG (UNIT, FILE, NXSUB, NYSUB)
 use giza, only:giza_close_devices
 implicit none
 integer,       intent(in) :: UNIT
 character*(*), intent(in) :: FILE
 integer,       intent(in) :: NXSUB, NYSUB
 integer, external :: PGOPEN

 ! as pgbeg.f: close any open devices, and return 1 on success
 call giza_close_devices
 PGBEG = PGOPEN(FILE)
 if (PGBEG > 0) then
    call PGSUBP(NXSUB, NYSUB)
    PGBEG = 1
 endif
 ! UNIT is the Fortran I/O unit from the PGPLOT calling sequence.
 ! giza opens the device from FILE, so the unit number is not used.
 if (UNIT < -huge(UNIT)) PGBEG = PGBEG

end function PGBEG

!------------------------------------------------------------------------
! Module: PGBIN -- histogram of binned data
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGBIN (NBIN, X, DATA, CENTER)
 use, intrinsic :: iso_c_binding, only:c_int,c_float
 implicit none
 integer, intent(in) :: NBIN
 real,    intent(in) :: X(*), DATA(*)
 logical, intent(in) :: CENTER
 integer(kind=c_int) :: iflag

 interface
    subroutine draw_bin_tops(n,x,dat,centre) bind(C, name="_giza_draw_bin_tops")
      import :: c_int, c_float
      integer(kind=c_int), intent(in), value :: n,centre
      real(kind=c_float), intent(in) :: x(*),dat(*)
    end subroutine draw_bin_tops
 end interface

 if (CENTER) then
    iflag = 1
 else
    iflag = 0
 endif

 call draw_bin_tops(NBIN, X, DATA, iflag)

end subroutine PGBIN

!------------------------------------------------------------------------
! Module: PGBOX -- draw labeled frame around viewport
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGBOX (XOPT, XTICK, NXSUB, YOPT, YTICK, NYSUB)
 use giza, only:giza_box
 implicit none
 character*(*), intent(in) :: XOPT, YOPT
 real,          intent(in) :: XTICK, YTICK
 integer,       intent(in) :: NXSUB, NYSUB

 call giza_box(XOPT, XTICK, NXSUB, YOPT, YTICK, NYSUB)

end subroutine PGBOX

!------------------------------------------------------------------------
! Module: PGCIRC -- draw a circle, using fill-area attributes
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGCIRC (XCENT, YCENT, RADIUS)
 use giza, only:giza_circle
 implicit none
 real, intent(in) :: XCENT, YCENT, RADIUS

 call giza_circle(XCENT,YCENT,RADIUS)

end subroutine PGCIRC
!------------------------------------------------------------------------
! Module: PGCLOS -- close the selected graphics device
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGCLOS
 use giza, only:giza_close_device
 implicit none

 call giza_close_device

end subroutine PGCLOS

!------------------------------------------------------------------------
! Module: PGCONB -- contour map of a 2D data array, with blanking
! Status: IMPLEMENTED
!
! The contours have the current line style, whatever the sign of NC. They go
! straight from side to side of a cell.
!------------------------------------------------------------------------
subroutine PGCONB (A, IDIM, JDIM, I1, I2, J1, J2, C, NC, TR, BLANK)
 use, intrinsic :: iso_c_binding, only:c_int,c_float
 use gizapgplot, only:convert_tr_to_affine
 implicit none
 integer, intent(in) :: IDIM, JDIM, I1, I2, J1, J2, NC
 real,    intent(in) :: A(IDIM,JDIM), C(*), TR(6), BLANK
 real                :: affine(6)

 interface
    subroutine draw_pgconb(sizex,sizey,data,i1,i2,j1,j2,ncont,cont,affine,blank) &
       bind(C, name="_giza_draw_pgconb")
      import
      integer(kind=c_int), intent(in), value :: sizex,sizey,i1,i2,j1,j2,ncont
      real(kind=c_float), intent(in) :: data(*),cont(*),affine(6)
      real(kind=c_float), intent(in), value :: blank
    end subroutine draw_pgconb
 end interface

 call convert_tr_to_affine(tr,affine)
 call draw_pgconb(idim,jdim,a,i1-1,i2-1,j1-1,j2-1,nc,C,affine,blank)

end subroutine PGCONB

!------------------------------------------------------------------------
! Module: PGCONF -- fill between two contours
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGCONF (A, IDIM, JDIM, I1, I2, J1, J2, C1, C2, TR)
 use giza,       only:giza_contour_fill
 use gizapgplot, only:convert_tr_to_affine
 implicit none
 integer, intent(in) :: IDIM, JDIM, I1, I2, J1, J2
 real,    intent(in) :: A(IDIM,JDIM), C1, C2, TR(6)
 real                :: affine(6)

 call convert_tr_to_affine(tr,affine)
 call giza_contour_fill(idim,jdim,a,i1-1,i2-1,j1-1,j2-1,c1,c2,affine)

end subroutine PGCONF

!------------------------------------------------------------------------
! Module: PGCONL -- label contour map of a 2D data array
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGCONL (A, IDIM, JDIM, I1, I2, J1, J2, C, TR, LABEL, INTVAL, MININT)
 use giza,       only:giza_contour_labelled
 use gizapgplot, only:convert_tr_to_affine
 implicit none
 integer,       intent(in) :: IDIM, JDIM, I1, J1, I2, J2, INTVAL, MININT
 real,          intent(in) :: A(IDIM,JDIM), C, TR(6)
 character*(*), intent(in) :: LABEL
 real                      :: affine(6)

 call convert_tr_to_affine(tr,affine)
 call giza_contour_labelled(idim,jdim,a,i1-1,i2-1,j1-1,j2-1,c,affine, &
      trim(LABEL),intval,minint)

end subroutine PGCONL

!------------------------------------------------------------------------
! Module: PGCONS -- contour map of a 2D data array (fast algorithm)
! Status: IMPLEMENTED
!
! The contours have the current line style, whatever the sign of NC. They go
! straight from side to side of a cell.
!------------------------------------------------------------------------
subroutine PGCONS (A, IDIM, JDIM, I1, I2, J1, J2, C, NC, TR)
 use, intrinsic :: iso_c_binding, only:c_int,c_float
 use gizapgplot, only:convert_tr_to_affine
 implicit none
 integer, intent(in) :: IDIM, JDIM, I1, I2, J1, J2, NC
 real,    intent(in) :: A(IDIM,JDIM), C(*), TR(6)
 real                :: affine(6)

 interface
    subroutine draw_pgcons(sizex,sizey,data,i1,i2,j1,j2,ncont,cont,affine) &
       bind(C, name="_giza_draw_pgcons")
      import
      integer(kind=c_int), intent(in), value :: sizex,sizey,i1,i2,j1,j2,ncont
      real(kind=c_float), intent(in) :: data(*),cont(*),affine(6)
    end subroutine draw_pgcons
 end interface

 call convert_tr_to_affine(tr,affine)
 call draw_pgcons(idim,jdim,a,i1-1,i2-1,j1-1,j2-1,nc,C,affine)

end subroutine PGCONS

!------------------------------------------------------------------------
! Module: PGCONT -- contour map of a 2D data array (contour-following)
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGCONT (A, IDIM, JDIM, I1, I2, J1, J2, C, NC, TR)
 use giza,       only:giza_contour
 use gizapgplot, only:convert_tr_to_affine
 implicit none
 integer, intent(in) :: IDIM, JDIM, I1, J1, I2, J2, NC
 real,    intent(in) :: A(IDIM,JDIM), C(*), TR(6)
 real                :: affine(6)

 interface
    subroutine restart_dashes() bind(C, name="_giza_restart_dashes")
    end subroutine restart_dashes
 end interface

 call convert_tr_to_affine(tr,affine)
 call giza_contour(idim,jdim,a,i1-1,i2-1,j1-1,j2-1,nc,C,affine)
 ! PGPLOT sets the line style at the end, also if it has not changed it
 if (NC < 0) call restart_dashes()

end subroutine PGCONT

!------------------------------------------------------------------------
! Module: PGCONX -- contour map of a 2D data array (non rectangular)
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGCONX (A, IDIM, JDIM, I1, I2, J1, J2, C, NC, PLOT)
 implicit none
 integer, intent(in) :: IDIM, JDIM, I1, I2, J1, J2, NC
 real,    intent(in) :: A(IDIM,JDIM), C(*)
 external :: PLOT

 integer :: IM(4), JM(4)
 integer :: CASTAB(3,3,3)
 integer :: SH(0:4)
 real    :: H(0:4), XH(0:4), YH(0:4)
 real    :: TEMP1, TEMP2, DMIN, DMAX
 real    :: X1, X2, Y1, Y2, Z
 integer :: I, J, K, M, M1, M2, M3, CASVAL, NCA
 integer :: VIS0, VIS1

 interface
    subroutine restart_dashes() bind(C, name="_giza_restart_dashes")
    end subroutine restart_dashes
 end interface

 data IM /0,1,1,0/
 data JM /0,0,1,1/
 ! castab(sh1+2, sh2+2, sh3+2) -- Fortran 1-based
 ! castab(sh1+2,sh2+2,sh3+2) -- transposed from C row-major to Fortran column-major
 data CASTAB / &
   0,0,9, 0,1,5, 7,4,8, &
   0,3,6, 2,3,2, 6,3,0, &
   8,4,7, 5,1,0, 9,0,0 /

 NCA = abs(NC)
 VIS0 = 0
 ! Centre sample is filled in later; start defined so every element is set.
 H = 0.0
 XH = 0.0
 YH = 0.0
 VIS1 = 1

 do J = J2-1, J1, -1
    do I = I1, I2-1
       TEMP1 = min(A(I,J), A(I,J+1))
       TEMP2 = min(A(I+1,J), A(I+1,J+1))
       DMIN = min(TEMP1, TEMP2)

       TEMP1 = max(A(I,J), A(I,J+1))
       TEMP2 = max(A(I+1,J), A(I+1,J+1))
       DMAX = max(TEMP1, TEMP2)

       if (DMAX < C(1) .or. DMIN > C(NCA)) cycle

       do K = 1, NCA
          if (C(K) < DMIN .or. C(K) > DMAX) cycle

          do M = 4, 0, -1
             if (M > 0) then
                H(M) = A(I+IM(M), J+JM(M)) - C(K)
                XH(M) = real(I + IM(M))
                YH(M) = real(J + JM(M))
             else
                H(0) = 0.25 * (H(1) + H(2) + H(3) + H(4))
                XH(0) = 0.5 * real(2*I + 1)
                YH(0) = 0.5 * real(2*J + 1)
             endif
             if (H(M) > 0.0) then
                SH(M) = 1
             else if (H(M) < 0.0) then
                SH(M) = -1
             else
                SH(M) = 0
             endif
          enddo

          do M = 1, 4
             M1 = M
             M2 = 0
             if (M /= 4) then
                M3 = M + 1
             else
                M3 = 1
             endif

             CASVAL = CASTAB(SH(M1)+2, SH(M2)+2, SH(M3)+2)
             if (CASVAL == 0) cycle

             select case (CASVAL)
             case (1)
                X1=XH(M1); Y1=YH(M1); X2=XH(M2); Y2=YH(M2)
             case (2)
                X1=XH(M2); Y1=YH(M2); X2=XH(M3); Y2=YH(M3)
             case (3)
                X1=XH(M3); Y1=YH(M3); X2=XH(M1); Y2=YH(M1)
             case (4)
                X1=XH(M1); Y1=YH(M1)
                X2=(H(M2)*XH(M3)-H(M3)*XH(M2))/(H(M2)-H(M3))
                Y2=(H(M2)*YH(M3)-H(M3)*YH(M2))/(H(M2)-H(M3))
             case (5)
                X1=XH(M2); Y1=YH(M2)
                X2=(H(M3)*XH(M1)-H(M1)*XH(M3))/(H(M3)-H(M1))
                Y2=(H(M3)*YH(M1)-H(M1)*YH(M3))/(H(M3)-H(M1))
             case (6)
                X1=XH(M3); Y1=YH(M3)
                X2=(H(M3)*XH(M2)-H(M2)*XH(M3))/(H(M3)-H(M2))
                Y2=(H(M3)*YH(M2)-H(M2)*YH(M3))/(H(M3)-H(M2))
             case (7)
                X1=(H(M1)*XH(M2)-H(M2)*XH(M1))/(H(M1)-H(M2))
                Y1=(H(M1)*YH(M2)-H(M2)*YH(M1))/(H(M1)-H(M2))
                X2=(H(M2)*XH(M3)-H(M3)*XH(M2))/(H(M2)-H(M3))
                Y2=(H(M2)*YH(M3)-H(M3)*YH(M2))/(H(M2)-H(M3))
             case (8)
                X1=(H(M2)*XH(M3)-H(M3)*XH(M2))/(H(M2)-H(M3))
                Y1=(H(M2)*YH(M3)-H(M3)*YH(M2))/(H(M2)-H(M3))
                X2=(H(M3)*XH(M1)-H(M1)*XH(M3))/(H(M3)-H(M1))
                Y2=(H(M3)*YH(M1)-H(M1)*YH(M3))/(H(M3)-H(M1))
             case (9)
                X1=(H(M3)*XH(M1)-H(M1)*XH(M3))/(H(M3)-H(M1))
                Y1=(H(M3)*YH(M1)-H(M1)*YH(M3))/(H(M3)-H(M1))
                X2=(H(M1)*XH(M2)-H(M2)*XH(M1))/(H(M1)-H(M2))
                Y2=(H(M1)*YH(M2)-H(M2)*YH(M1))/(H(M1)-H(M2))
             end select

             Z = C(K)
             call PLOT(VIS0, X1, Y1, Z)
             call PLOT(VIS1, X2, Y2, Z)
          enddo
       enddo
    enddo
 enddo

 ! PGPLOT sets the line style at the end
 if (NC /= 0) call restart_dashes()

end subroutine PGCONX

!------------------------------------------------------------------------
! Module: PGCTAB -- install the color table to be used by PGIMAG
! Status: PARTIALLY IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGCTAB(L, R, G, B, NC, CONTRA, BRIGHT)
 use giza, only:giza_set_colour_table
 implicit none
 integer, intent(in) :: NC
 real,    intent(in) :: L(NC), R(NC), G(NC), B(NC), CONTRA, BRIGHT

 call giza_set_colour_table(L, R, G, B, NC, CONTRA, BRIGHT)

end subroutine PGCTAB

!------------------------------------------------------------------------
! Module: PGCURS -- read cursor position
! Status: IMPLEMENTED
!------------------------------------------------------------------------
integer function PGCURS (X, Y, CH)
 use, intrinsic :: iso_c_binding, only:c_char, c_float, c_int
 implicit none
 real,          intent(inout) :: X, Y
 character*(*), intent(out)   :: CH
 character(kind=c_char) :: key

 interface
    integer(c_int) function read_cursor(x, y, ch) bind(C, name="_giza_read_pgplot_cursor")
     import
     real(c_float), intent(inout) :: x, y
     character(kind=c_char), intent(out) :: ch
    end function read_cursor
 end interface

 PGCURS = read_cursor(X, Y, key)
 CH = key

end function PGCURS

!------------------------------------------------------------------------
! Module: PGDRAW -- draw a line from the current pen position to a point
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGDRAW (X, Y)
 use, intrinsic :: iso_c_binding, only:c_float
 implicit none
 real, intent(in) :: X, Y

 interface
    subroutine draw_from_pen(x, y) bind(C, name="_giza_draw_from_pen")
      import :: c_float
      real(kind=c_float), intent(in), value :: x, y
    end subroutine draw_from_pen
 end interface

 call draw_from_pen(X, Y)

end subroutine PGDRAW

!------------------------------------------------------------------------
! Module: PGEBUF -- end batch of output (buffer)
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGEBUF
 implicit none

 interface
    subroutine end_batch() bind(C, name="_giza_end_batch")
    end subroutine end_batch
 end interface

 call end_batch()

end subroutine PGEBUF

!------------------------------------------------------------------------
! Module: PGEND -- close all open graphics devices
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGEND
 use giza, only:giza_close_devices
 implicit none

 call giza_close_devices

end subroutine PGEND

!------------------------------------------------------------------------
! Module: PGENV -- set window and viewport and draw labeled frame
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGENV (XMIN, XMAX, YMIN, YMAX, JUST, AXIS)
 use, intrinsic :: iso_c_binding, only:c_float,c_int
 implicit none
 real,    intent(in) :: XMIN, XMAX, YMIN, YMAX
 integer, intent(in) :: JUST, AXIS

 interface
    subroutine set_environment(xmin,xmax,ymin,ymax,just,axis) &
         bind(C, name="_giza_set_pgplot_environment")
      import :: c_float, c_int
      real(kind=c_float), intent(in), value :: xmin,xmax,ymin,ymax
      integer(kind=c_int), intent(in), value :: just,axis
    end subroutine set_environment
 end interface

 call set_environment(XMIN, XMAX, YMIN, YMAX, JUST, AXIS)

end subroutine PGENV

!------------------------------------------------------------------------
! Module: PGERAS -- erase all graphics from current page
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGERAS
 implicit none

 interface
    subroutine erase_page() bind(C, name="_giza_erase_page")
    end subroutine erase_page
 end interface

 call erase_page()

end subroutine PGERAS

!------------------------------------------------------------------------
! Module: PGERR1 -- horizontal or vertical error bar
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGERR1 (DIR, X, Y, E, T)
 implicit none
 integer, intent(in) :: DIR
 real,    intent(in) :: X, Y, E
 real,    intent(in) :: T
 real, dimension(1) :: xi,yi,ei

 xi(1) = x
 yi(1) = y
 ei(1) = e
 call PGERRB(DIR,1,XI,YI,EI,T)

end subroutine PGERR1

!------------------------------------------------------------------------
! Module: PGERRB -- horizontal or vertical error bar
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGERRB (DIR, N, X, Y, E, T)
 use giza, only:giza_error_bars
 implicit none
 integer, intent(in) :: DIR, N
 real,    intent(in) :: X(*), Y(*), E(*)
 real,    intent(in) :: T

 call giza_error_bars(DIR, N, X, Y, E, T)

end subroutine PGERRB

!------------------------------------------------------------------------
! Module: PGERRX -- horizontal error bar
! Status: IMPLEMENTED
!------------------------------------------------------------------------

subroutine PGERRX (N, X1, X2, Y, T)
 use giza, only:giza_error_bars_x
 implicit none
 integer, intent(in) :: N
 real,    intent(in) :: X1(*), X2(*), Y(*)
 real,    intent(in) :: T

 call giza_error_bars_x(N, X1, X2, Y, T)

end subroutine PGERRX

!------------------------------------------------------------------------
! Module: PGERRY -- vertical error bar
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGERRY (N, X, Y1, Y2, T)
 use giza, only:giza_error_bars_y
 implicit none
 integer, intent(in) :: N
 real,    intent(in) :: X(*), Y1(*), Y2(*)
 real,    intent(in) :: T

 call giza_error_bars_y(N, X, Y1, Y2, T)

end subroutine PGERRY

!------------------------------------------------------------------------
! Module: PGETXT -- erase text from graphics display
! Status: NOT IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGETXT
 implicit none
end subroutine PGETXT

!------------------------------------------------------------------------
! Module: PGFUNT -- function defined by X = F(T), Y = G(T)
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGFUNT (FX, FY, N, TMIN, TMAX, PGFLAG)
 use, intrinsic :: iso_c_binding, only:c_float,c_int
 implicit none
 real,    external   :: FX, FY
 integer, intent(in) :: N
 real,    intent(in) :: TMIN, TMAX
 integer, intent(in) :: PGFLAG

 interface
    subroutine draw_function(funcx,funcy,n,tmin,tmax,flag) bind(C, name="_giza_draw_pgplot_function_t")
      import :: c_float, c_int
      interface
       function funcx(x) bind(C)
         import :: c_float
         real(kind=c_float), intent(in) :: x
         real(kind=c_float) :: funcx
       end function funcx
       function funcy(x) bind(C)
         import :: c_float
         real(kind=c_float), intent(in) :: x
         real(kind=c_float) :: funcy
       end function funcy
      end interface
      integer(kind=c_int), intent(in), value :: n,flag
      real(kind=c_float), intent(in), value :: tmin,tmax
    end subroutine draw_function
 end interface

 call draw_function(FX, FY, N, TMIN, TMAX, PGFLAG)

end subroutine PGFUNT

!------------------------------------------------------------------------
! Module: PGFUNX -- function defined by Y = F(X)
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGFUNX (FY, N, XMIN, XMAX, PGFLAG)
 use, intrinsic :: iso_c_binding, only:c_float,c_int
 implicit none
 real, external :: FY
 integer, intent(in) :: N
 real,    intent(in) :: XMIN, XMAX
 integer, intent(in) :: PGFLAG

 interface
    subroutine draw_function(func,n,xmin,xmax,flag) bind(C, name="_giza_draw_pgplot_function_x")
      import :: c_float, c_int
      interface
       function func(x) bind(C)
         import :: c_float
         real(kind=c_float), intent(in) :: x
         real(kind=c_float) :: func
       end function func
      end interface
      integer(kind=c_int), intent(in), value :: n,flag
      real(kind=c_float), intent(in), value :: xmin,xmax
    end subroutine draw_function
 end interface

 call draw_function(FY, N, XMIN, XMAX, PGFLAG)

end subroutine PGFUNX

!------------------------------------------------------------------------
! Module: PGFUNY -- function defined by X = F(Y)
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGFUNY (FX, N, YMIN, YMAX, PGFLAG)
 use, intrinsic :: iso_c_binding, only:c_float,c_int
 implicit none
 real, external :: FX
 integer, intent(in) :: N
 real,    intent(in) :: YMIN, YMAX
 integer, intent(in) :: PGFLAG

 interface
    subroutine draw_function(func,n,ymin,ymax,flag) bind(C, name="_giza_draw_pgplot_function_y")
      import :: c_float, c_int
      interface
       function func(x) bind(C)
         import :: c_float
         real(kind=c_float), intent(in) :: x
         real(kind=c_float) :: func
       end function func
      end interface
      integer(kind=c_int), intent(in), value :: n,flag
      real(kind=c_float), intent(in), value :: ymin,ymax
    end subroutine draw_function
 end interface

 call draw_function(FX, N, YMIN, YMAX, PGFLAG)

end subroutine PGFUNY

!------------------------------------------------------------------------
! Module: PGGRAY -- gray-scale map of a 2D data array
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGGRAY (A, IDIM, JDIM, I1, I2, J1, J2, FG, BG, TR)
 use giza,       only:giza_render_gray_shade,giza_extend_none,giza_filter_nearest
 use gizapgplot, only:convert_tr_to_image_affine,is_in_array
 implicit none
 integer, intent(in) :: IDIM, JDIM, I1, I2, J1, J2
 real,    intent(in) :: A(IDIM,JDIM), FG, BG, TR(6)
 real, dimension(6)  :: affine

 if (is_in_array(idim,jdim,i2,j2) == 0) return
 call convert_tr_to_image_affine(tr,i1,j1,affine)
 call giza_render_gray_shade(idim,jdim,a,i1-1,i2-1,j1-1,j2-1,fg,bg,giza_extend_none,giza_filter_nearest,affine)

end subroutine PGGRAY

!------------------------------------------------------------------------
! Module: PGHI2D -- cross-sections through a 2D data array
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGHI2D (DATA, NXV, NYV, IX1, IX2, IY1, IY2, X, IOFF, BIAS, CENTER, YLIMS)
 use, intrinsic :: iso_c_binding, only:c_float,c_int
 implicit none
 integer, intent(in)    :: NXV, NYV, IX1, IX2, IY1, IY2
 real,    intent(in)    :: DATA(NXV,NYV)
 real,    intent(in)    :: X(*)
 integer, intent(in)    :: IOFF
 real,    intent(in)    :: BIAS
 logical, intent(in)    :: CENTER
 real,    intent(inout) :: YLIMS(*)

 interface
    subroutine draw_cross_sections(data,nxv,nyv,ix1,ix2,iy1,iy2,x,ioff,bias,centre,ylims) &
       bind(C, name="_giza_draw_cross_sections")
      import
      real(kind=c_float), intent(in) :: data(*),x(*)
      integer(kind=c_int), intent(in), value :: nxv,nyv,ix1,ix2,iy1,iy2,ioff,centre
      real(kind=c_float), intent(in), value :: bias
      real(kind=c_float), intent(inout) :: ylims(*)
    end subroutine draw_cross_sections
 end interface

 call draw_cross_sections(DATA,NXV,NYV,IX1,IX2,IY1,IY2,X,IOFF,BIAS,merge(1,0,CENTER),YLIMS)

end subroutine PGHI2D

!------------------------------------------------------------------------
! Module: PGHIST -- histogram of unbinned data
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGHIST(N, DATA, DATMIN, DATMAX, NBIN, PGFLAG)
 use, intrinsic :: iso_c_binding, only:c_int,c_float
 implicit none
 integer, intent(in) :: N
 real,    intent(in) :: DATA(*)
 real,    intent(in) :: DATMIN, DATMAX
 integer, intent(in) :: NBIN, PGFLAG

 interface
    subroutine draw_histogram(n,dat,min,max,nbin,flag) &
       bind(C, name="_giza_draw_pgplot_histogram")
      import
      integer(kind=c_int), intent(in), value :: n,nbin,flag
      real(kind=c_float), intent(in) :: dat(*)
      real(kind=c_float), intent(in), value :: min,max
    end subroutine draw_histogram
 end interface

 call draw_histogram(int(N,kind=c_int),DATA,real(DATMIN,kind=c_float),&
                     real(DATMAX,kind=c_float),int(NBIN,kind=c_int),int(PGFLAG,kind=c_int))

end subroutine PGHIST

!------------------------------------------------------------------------
! Module: PGIDEN -- write username, date, and time at bottom of plot
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGIDEN
 use giza, only:giza_print_id
 implicit none

 call giza_print_id()

end subroutine PGIDEN

!------------------------------------------------------------------------
! Module: PGIMAG -- color image from a 2D data array
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGIMAG (A, IDIM, JDIM, I1, I2, J1, J2, A1, A2, TR)
 use giza,       only:giza_render,giza_extend_none,giza_filter_nearest
 use gizapgplot, only:convert_tr_to_image_affine,is_in_array
 implicit none
 integer, intent(in) :: IDIM, JDIM, I1, I2, J1, J2
 real,    intent(in) :: A(IDIM,JDIM), A1, A2, TR(6)
 real                :: affine(6)

 if (is_in_array(idim,jdim,i2,j2) == 0) return
 call convert_tr_to_image_affine(tr,i1,j1,affine)
 call giza_render(idim,jdim,a,i1-1,i2-1,j1-1,j2-1,a1,a2,giza_extend_none,giza_filter_nearest,affine)

end subroutine PGIMAG

!------------------------------------------------------------------------
! Module: PGLAB -- write labels for x-axis, y-axis, and top of plot
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGLAB (XLBL, YLBL, TOPLBL)
 use giza, only:giza_label
 implicit none
 character*(*), intent(in) :: XLBL, YLBL, TOPLBL

 call giza_label(XLBL,YLBL,TOPLBL)

end subroutine PGLAB

!------------------------------------------------------------------------
! Module: PGLCUR -- draw a line using the cursor
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGLCUR (MAXPT, NPT, X, Y)
 use giza, only:giza_mark_line
 implicit none
 integer, intent(in) :: MAXPT
 integer, intent(inout) :: NPT
 real,    intent(inout) :: X(*), Y(*)

 call giza_mark_line(MAXPT, NPT, X, Y)

end subroutine PGLCUR

!------------------------------------------------------------------------
! Module: PGLDEV -- list available device types on standard output
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGLDEV
 use giza, only:giza_print_device_list
 implicit none

 call giza_print_device_list()

end subroutine PGLDEV

!------------------------------------------------------------------------
! Module: PGLEN -- find length of a string in a variety of units
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGLEN (UNITS, STRING, XL, YL)
 use gizapgplot, only:units_giza
 use giza,       only:giza_qtextlen,giza_get_viewport,giza_units_normalized
 implicit none
 real,          intent(out) :: XL, YL
 integer,       intent(in) :: UNITS
 character*(*), intent(in) :: STRING
 real :: X1, X2, Y1, Y2

 ! trailing blanks are included in the length, unlike in PGPTXT and PGQTXT
 if (UNITS == 5) then
    ! fraction of the viewport size, which has no equivalent in giza
    call giza_get_viewport(giza_units_normalized,X1,X2,Y1,Y2)
    call giza_qtextlen(giza_units_normalized,STRING,XL,YL)
    XL = XL/(X2 - X1)
    YL = YL/(Y2 - Y1)
 else
    call giza_qtextlen(units_giza(UNITS),STRING,XL,YL)
 endif

end subroutine PGLEN

!------------------------------------------------------------------------
! Module: PGLINE -- draw a polyline (curve defined by line-segments)
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGLINE (N, XPTS, YPTS)
 use giza, only:giza_line
 implicit none
 integer, intent(in) :: N
 real,    intent(in) :: XPTS(*), YPTS(*)

 call giza_line(N,XPTS,YPTS)

end subroutine PGLINE

!------------------------------------------------------------------------
! Module: PGMOVE -- move pen (change current pen position)
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGMOVE (X, Y)
 use giza, only:giza_move
 implicit none
 real, intent(in) :: X, Y

 call giza_move(X, Y)

end subroutine PGMOVE

!------------------------------------------------------------------------
! Module: PGMTXT -- write text at position relative to viewport
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGMTXT (SIDE, DISP, COORD, FJUST, TEXT)
 use giza, only:giza_annotate
 implicit none
 character*(*), intent(in) :: SIDE, TEXT
 real, intent(in) :: DISP, COORD, FJUST

 call giza_annotate(SIDE,DISP,COORD,FJUST,TEXT(:LEN_TRIM(TEXT)))

end subroutine PGMTXT

!------------------------------------------------------------------------
! Module: PGNCUR -- mark a set of points using the cursor
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGNCUR (MAXPT, NPT, X, Y, SYMBOL)
 use giza, only:giza_mark_points_ordered
 implicit none
 integer, intent(in)    :: MAXPT
 integer, intent(inout) :: NPT
 real,    intent(inout) :: X(*), Y(*)
 integer, intent(in)    :: SYMBOL

 call giza_mark_points_ordered(MAXPT, NPT, X, Y, SYMBOL)

end subroutine PGNCUR

!------------------------------------------------------------------------
! Module: PGNUMB -- convert a number into a plotable character string
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGNUMB (MM, PP, FORM, STRING, NC)
 use giza, only:giza_format_number
 implicit none
 integer,       intent(in)  :: MM, PP, FORM
 character*(*), intent(out) :: STRING
 integer,       intent(out) :: NC

 call giza_format_number(mm,pp,form,string)
 nc = len_trim(string)

end subroutine PGNUMB

!------------------------------------------------------------------------
! Module: PGOLIN -- mark a set of points using the cursor
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGOLIN (MAXPT, NPT, X, Y, SYMBOL)
 use giza, only:giza_mark_points
 implicit none
 integer, intent(in)    :: MAXPT
 integer, intent(inout) :: NPT
 real,    intent(inout) :: X(*), Y(*)
 integer, intent(in)    :: SYMBOL

 call giza_mark_points(maxpt,npt,x,y,symbol)

end subroutine PGOLIN

!------------------------------------------------------------------------
! Module: PGOPEN -- open a graphics device
! Status: IMPLEMENTED
!------------------------------------------------------------------------
integer function PGOPEN (DEVICE)
 use giza, only:giza_open_device,giza_set_colour_palette,giza_colour_palette_pgplot,giza_draw_background,giza_query_device
 use giza, only:giza_get_page_style,giza_page_style_pgplot
! use giza, only:giza_open_device_size,giza_units_mm,giza_units_inches
 implicit none
 character*(*), intent(in) :: DEVICE
 character(len=16) :: is_hardcopy
 integer :: style

 interface
    subroutine init_pgplot_colours() bind(C, name="_giza_init_pgplot_colours")
    end subroutine init_pgplot_colours
    integer(kind=c_int) function has_pgplot_page() bind(C, name="_giza_has_pgplot_page")
      use, intrinsic :: iso_c_binding, only:c_int
    end function has_pgplot_page
 end interface

! print*,'giza units mm = ',giza_units_mm
! pgopen = giza_open_device_size(device,'giza',11.0,8.5,giza_units_inches)
 call giza_get_page_style(style)
 if (style == giza_page_style_pgplot) then
    pgopen = giza_open_device(device,'pgplot')
 else
    pgopen = giza_open_device(device,'giza')
 endif

 if (pgopen > 0 .and. (style == giza_page_style_pgplot .or. has_pgplot_page() /= 0)) then
    call init_pgplot_colours()
 elseif (pgopen > 0) then
    ! in Giza's style this is white on black on every device but windows with PGPLOT's page
    call giza_set_colour_palette(giza_colour_palette_pgplot)
    call giza_query_device('hardcopy', is_hardcopy)
    if (trim(is_hardcopy) /= 'YES') then
       call giza_draw_background()
    endif
 endif

end function PGOPEN

!------------------------------------------------------------------------
! Module: PGPAGE -- advance to new page
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGPAGE
 use giza, only:giza_change_page
 implicit none

 call giza_change_page

end subroutine PGPAGE

!------------------------------------------------------------------------
! Module: PGPANL -- switch to a different panel on the view surface
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGPANL(IX, IY)
 use giza, only:giza_set_panel
 implicit none
 integer, intent(in) :: IX, IY

 call giza_set_panel(IX, IY)

end subroutine PGPANL

!------------------------------------------------------------------------
! Module: PGPAP -- change the size of the view surface
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGPAP (WIDTH, ASPECT)
 use, intrinsic :: iso_c_binding, only:c_float
 implicit none
 real, intent(in) :: WIDTH, ASPECT

 interface
    subroutine set_paper_shape(width,aspect) bind(C, name="_giza_set_paper_shape")
      import
      real(kind=c_float), intent(in), value :: width,aspect
    end subroutine set_paper_shape
 end interface

 call set_paper_shape(real(WIDTH,kind=c_float),real(ASPECT,kind=c_float))

end subroutine PGPAP

!------------------------------------------------------------------------
! Module: PGPIXL -- draw pixels
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGPIXL (IA, IDIM, JDIM, I1, I2, J1, J2, X1, X2, Y1, Y2)
 use, intrinsic :: iso_c_binding, only:c_int,c_float
 implicit none
 integer, intent(in) :: IDIM, JDIM, I1, I2, J1, J2
 integer, intent(in) :: IA(IDIM,JDIM)
 real,    intent(in) :: X1, X2, Y1, Y2

 interface
    subroutine draw_pixels(ia,idim,jdim,i1,i2,j1,j2,x1,x2,y1,y2) &
       bind(C, name="_giza_draw_pgplot_pixels")
      import
      integer(kind=c_int), intent(in) :: ia(*)
      integer(kind=c_int), intent(in), value :: idim,jdim,i1,i2,j1,j2
      real(kind=c_float), intent(in), value :: x1,x2,y1,y2
    end subroutine draw_pixels
 end interface

 call draw_pixels(IA, IDIM, JDIM, I1, I2, J1, J2, X1, X2, Y1, Y2)

end subroutine PGPIXL

!------------------------------------------------------------------------
! Module: PGPNTS -- draw several graph markers, not all the same
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGPNTS (N, X, Y, SYMBOL, NS)
 use giza, only:giza_single_point
 implicit none
 integer, intent(in) :: N, NS
 real,    intent(in) :: X(*), Y(*)
 integer, intent(in) :: SYMBOL(*)
 integer :: I, ISYM

 do I = 1, N
    if (I <= NS) then
       ISYM = SYMBOL(I)
    else
       ISYM = SYMBOL(1) ! as in pgpnts.f
    endif
    call giza_single_point(X(I), Y(I), ISYM)
 enddo

end subroutine PGPNTS

!------------------------------------------------------------------------
! Module: PGPOLY -- draw a polygon, using fill-area attributes
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGPOLY (N, XPTS, YPTS)
 use giza, only:giza_polygon
 implicit none
 integer, intent(in) :: N
 real,    intent(in) :: XPTS(*), YPTS(*)

 call giza_polygon(N, XPTS, YPTS)

end subroutine PGPOLY

!------------------------------------------------------------------------
! Module: PGPT -- draw several graph markers
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGPT (N, XPTS, YPTS, SYMBOL)
 use giza, only:giza_points
 implicit none
 integer, intent(in) :: N
 real,    intent(in) :: XPTS(*), YPTS(*)
 integer, intent(in) :: SYMBOL

 call giza_points(n,xpts,ypts,symbol)

end subroutine PGPT

!------------------------------------------------------------------------
! Module: PGPT1 -- draw one graph marker
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGPT1 (XPT, YPT, SYMBOL)
 use giza, only:giza_single_point
 implicit none
 real,    intent(in) :: XPT, YPT
 integer, intent(in) :: SYMBOL

 call giza_single_point(xpt,ypt,symbol)

end subroutine PGPT1

!------------------------------------------------------------------------
! Module: PGPTXT -- write text at arbitrary position and angle
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGPTXT (X, Y, ANGLE, FJUST, TEXT)
 use giza, only:giza_ptext
 implicit none
 real,          intent(in) :: X, Y, ANGLE, FJUST
 character*(*), intent(in) :: TEXT

 call giza_ptext(X, Y, ANGLE, FJUST, TEXT(:LEN_TRIM(TEXT)))

end subroutine PGPTXT

!------------------------------------------------------------------------
! Module: PGQAH -- inquire arrow-head style
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGQAH (FS, ANGLE, BARB)
 use giza, only:giza_get_arrow_style
 implicit none
 integer, intent(out) :: FS
 real,    intent(out) :: ANGLE, BARB

 call giza_get_arrow_style(FS, ANGLE, BARB)

end subroutine PGQAH

!------------------------------------------------------------------------
! Module: PGQCF -- inquire character font
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGQCF (FONT)
 use, intrinsic :: iso_c_binding, only:c_int
 implicit none
 integer, intent(out) :: FONT

 interface
    subroutine get_pgplot_font(number) bind(C, name="_giza_get_pgplot_font")
      import :: c_int
      integer(kind=c_int), intent(out) :: number
    end subroutine get_pgplot_font
 end interface

 call get_pgplot_font(FONT)

end subroutine PGQCF

!------------------------------------------------------------------------
! Module: PGQCH -- inquire character height
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGQCH (SIZE)
 use giza, only:giza_get_character_height
 implicit none
 real, intent(out) :: SIZE

 call giza_get_character_height(SIZE)

end subroutine PGQCH

!------------------------------------------------------------------------
! Module: PGQCI -- inquire color index
! Status: IMPLEMENTED
!------------------------------------------------------------------------

subroutine PGQCI (CI)
 use giza, only:giza_get_colour_index
 implicit none
 integer, intent(out) :: CI

 call giza_get_colour_index(CI)

end subroutine PGQCI

!------------------------------------------------------------------------
! Module: PGQCIR -- inquire color index range
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGQCIR(ICILO, ICIHI)
 use giza, only:giza_get_colour_index_range
 implicit none
 integer, intent(out) :: ICILO, ICIHI

 call giza_get_colour_index_range(ICILO,ICIHI)

end subroutine PGQCIR

!------------------------------------------------------------------------
! Module: PGQCLP -- inquire clipping status
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGQCLP(STATE)
 use giza, only:giza_get_clipping
 implicit none
 integer, intent(out) :: STATE

 call giza_get_clipping(STATE)

end subroutine PGQCLP

!------------------------------------------------------------------------
! Module: PGQCOL -- inquire color capability
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGQCOL (CI1, CI2)
 use giza, only:giza_colour_index_min,giza_colour_index_max
 implicit none
 integer, intent(out) :: CI1, CI2

 CI1 = giza_colour_index_min
 CI2 = giza_colour_index_max

end subroutine PGQCOL

!------------------------------------------------------------------------
! Module: PGQCR  -- inquire color representation
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGQCR (CI, CR, CG, CB)
 use giza, only:giza_get_colour_representation
 implicit none
 integer, intent(in)  :: CI
 real,    intent(out) :: CR, CG, CB

 call giza_get_colour_representation(CI, CR, CG, CB)

end subroutine PGQCR

!------------------------------------------------------------------------
! Module: PGQCS  -- inquire character height in a variety of units
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGQCS(UNITS, XCH, YCH)
 use giza,       only:giza_get_character_size
 use gizapgplot, only:units_giza
 implicit none
 integer, intent(in)  :: UNITS
 real,    intent(out) :: XCH, YCH

 call giza_get_character_size(units_giza(UNITS), XCH, YCH)

end subroutine PGQCS

!------------------------------------------------------------------------
! Module: PGQDT -- inquire name of nth available device type
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGQDT(N, TYPE, TLEN, DESCR, DLEN, INTER)
 use, intrinsic :: iso_c_binding, only:c_int,c_char,c_null_char
 implicit none
 integer, intent(in) :: N
 character*(*), intent(out) :: TYPE, DESCR
 integer, intent(out) :: TLEN, DLEN, INTER

 interface
    integer(kind=c_int) function device_listing(n, type, descr, inter) &
         bind(C, name="_giza_device_listing")
      import :: c_int, c_char
      integer(kind=c_int), value, intent(in) :: n
      character(kind=c_char), dimension(*), intent(out) :: type, descr
      integer(kind=c_int), intent(out) :: inter
    end function device_listing
 end interface

 ! the sizes are GIZA_DEVLIST_TYPE and GIZA_DEVLIST_DESCR
 character(kind=c_char) :: ctype(16), cdescr(64)
 integer(kind=c_int) :: cinter, ierr
 integer :: i

 ierr = device_listing(int(N, c_int), ctype, cdescr, cinter)

 TYPE = ' '
 do i = 1, min(len(TYPE), size(ctype))
    if (ctype(i) == c_null_char) exit
    TYPE(i:i) = ctype(i)
 end do
 DESCR = ' '
 do i = 1, min(len(DESCR), size(cdescr))
    if (cdescr(i) == c_null_char) exit
    DESCR(i:i) = cdescr(i)
 end do

 TLEN = 0
 if (ierr == 0) TLEN = len_trim(TYPE)
 DLEN = len_trim(DESCR)
 INTER = cinter

end subroutine PGQDT

!------------------------------------------------------------------------
! Module: PGQFS -- inquire fill-area style
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGQFS (FS)
 use giza, only:giza_get_fill
 implicit none
 integer, intent(out) :: FS

 call giza_get_fill(FS)

end subroutine PGQFS

!------------------------------------------------------------------------
! Module: PGQHS -- inquire hatching style
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGQHS (ANGLE, SEPN, PHASE)
 use giza, only:giza_get_hatching_style
 implicit none
 real, intent(out) :: ANGLE, SEPN, PHASE

 call giza_get_hatching_style(ANGLE,SEPN,PHASE)

end subroutine PGQHS

!------------------------------------------------------------------------
! Module: PGQID -- inquire current device identifier
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGQID (ID)
 use giza, only:giza_get_device_id
 implicit none
 integer, intent(out) :: ID

 call giza_get_device_id(ID)

end subroutine PGQID

!------------------------------------------------------------------------
! Module: PGQINF -- inquire PGPLOT general information
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGQINF (ITEM, VALUE, LENGTH)
 use, intrinsic :: iso_c_binding, only:c_char,c_int,c_null_char
 implicit none
 character*(*), intent(in) :: ITEM
 character*(*), intent(out) :: VALUE
 integer,       intent(out) :: LENGTH

 interface
    subroutine query(item,value,size) bind(C, name="_giza_query_pgplot")
      import
      character(kind=c_char), intent(in) :: item(*)
      character(kind=c_char), intent(out) :: value(*)
      integer(kind=c_int), intent(in), value :: size
    end subroutine query
 end interface
 character(kind=c_char) :: text(len(VALUE)+1)
 integer :: i

 text(1) = c_null_char
 call query(trim(ITEM)//c_null_char, text, int(size(text),kind=c_int))
 VALUE = ' '
 LENGTH = 0
 do i = 1, len(VALUE)
    if (text(i) == c_null_char) exit
    VALUE(i:i) = text(i)
    LENGTH = i
 enddo

end subroutine PGQINF

!------------------------------------------------------------------------
! Module: PGQITF -- inquire image transfer function
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGQITF (ITF)
 use giza, only:giza_get_image_transfer_function
 implicit none
 integer, intent(out) :: ITF

 call giza_get_image_transfer_function(ITF)

end subroutine PGQITF

!------------------------------------------------------------------------
! Module: PGQLS -- inquire line style
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGQLS (LS)
 use, intrinsic :: iso_c_binding, only:c_int
 implicit none
 integer, intent(out) :: LS

 interface
    subroutine get_line_style(ls) bind(C, name="_giza_get_pgplot_line_style")
      import :: c_int
      integer(kind=c_int), intent(out) :: ls
    end subroutine get_line_style
 end interface

 call get_line_style(LS)

end subroutine PGQLS

!------------------------------------------------------------------------
! Module: PGQLW -- inquire line width
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGQLW (LW)
 use, intrinsic :: iso_c_binding, only:c_int
 implicit none
 integer, intent(out) :: LW

 interface
    subroutine get_line_width(lw) bind(C, name="_giza_get_fortran_line_width")
      import :: c_int
      integer(kind=c_int), intent(out) :: lw
    end subroutine get_line_width
 end interface

 call get_line_width(LW)

end subroutine PGQLW

!------------------------------------------------------------------------
! Module: PGQNDT -- inquire number of available device types
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGQNDT(N)
 use, intrinsic :: iso_c_binding, only:c_int
 implicit none
 integer, intent(out) :: N

 interface
    integer(kind=c_int) function device_count() bind(C, name="_giza_device_count")
      import :: c_int
    end function device_count
 end interface

 N = device_count()

end subroutine PGQNDT

!------------------------------------------------------------------------
! Module: PGQPOS -- inquire current pen position
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGQPOS (X, Y)
 use, intrinsic :: iso_c_binding, only:c_float
 implicit none
 real, intent(out) :: X, Y

 interface
    subroutine get_pen(x, y) bind(C, name="_giza_get_pen")
      import :: c_float
      real(kind=c_float), intent(out) :: x, y
    end subroutine get_pen
 end interface

 call get_pen(X, Y)

end subroutine PGQPOS

!------------------------------------------------------------------------
! Module: PGQTBG -- inquire text background color index
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGQTBG (TBCI)
 use giza, only:giza_get_text_background
 implicit none
 integer, intent(out) :: TBCI

 call giza_get_text_background(TBCI)

end subroutine PGQTBG

!------------------------------------------------------------------------
! Module: PGQTXT -- find bounding box of text string
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGQTXT (X, Y, ANGLE, FJUST, TEXT, XBOX, YBOX)
 use giza, only:giza_qtext
 implicit none
 real, intent(in) :: X, Y, ANGLE, FJUST
 character*(*), intent(in) :: TEXT
 real, intent(out) :: XBOX(4), YBOX(4)

 call giza_qtext(X, Y, ANGLE, FJUST, TEXT(:LEN_TRIM(TEXT)), XBOX, YBOX)

end subroutine PGQTXT

!------------------------------------------------------------------------
! Module: PGQVP -- inquire viewport size and position
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGQVP (UNITS, X1, X2, Y1, Y2)
 use giza,       only:giza_get_viewport
 use gizapgplot, only:units_giza
 implicit none
 integer, intent(in) :: UNITS
 real,   intent(out) :: X1, X2, Y1, Y2

 call giza_get_viewport(units_giza(UNITS), X1, X2, Y1, Y2)

end subroutine PGQVP

!------------------------------------------------------------------------
! Module: PGQVSZ -- inquire size of view surface
! Status: IMPLEMENTED
!-----------------------------------------------------------------------
subroutine PGQVSZ (UNITS, X1, X2, Y1, Y2)
 use, intrinsic :: iso_c_binding, only:c_int,c_float
 use gizapgplot, only:units_giza
 implicit none
 integer, intent(in)  :: UNITS
 real,    intent(out) :: X1, X2, Y1, Y2
 real(kind=c_float)   :: width, height

 interface
    subroutine get_view_surface(units,width,height) bind(C, name="_giza_get_view_surface")
      import
      integer(kind=c_int), intent(in), value :: units
      real(kind=c_float),  intent(out)       :: width,height
    end subroutine get_view_surface
 end interface

 call get_view_surface(int(units_giza(UNITS),kind=c_int),width,height)
 X1 = 0.
 X2 = real(width)
 Y1 = 0.
 Y2 = real(height)

end subroutine PGQVSZ

!------------------------------------------------------------------------
! Module: PGQWIN -- inquire window boundary coordinates
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGQWIN (X1, X2, Y1, Y2)
 use giza, only:giza_get_window
 implicit none
 real, intent(out) :: X1, X2, Y1, Y2

 call giza_get_window(X1, X2, Y1, Y2)

end subroutine PGQWIN

!------------------------------------------------------------------------
! Module: PGRECT -- draw a rectangle, using fill-area attributes
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGRECT (X1, X2, Y1, Y2)
 use giza, only:giza_rectangle
 implicit none
 real, intent(in) :: X1, X2, Y1, Y2

 call giza_rectangle(X1, X2, Y1, Y2)

end subroutine PGRECT

!------------------------------------------------------------------------
! Module: PGRND -- find the smallest `round' number greater than x
! Status: IMPLEMENTED
!------------------------------------------------------------------------
real function PGRND (X, NSUB)
 use giza, only:giza_round
 implicit none
 real,    intent(in)  :: X
 integer, intent(out) :: NSUB

 PGRND = giza_round(X, NSUB)

end function PGRND

!------------------------------------------------------------------------
! Module: PGRNGE -- choose axis limits
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGRNGE (X1, X2, XLO, XHI)
 implicit none
 real, intent(in)  :: X1, X2
 real, intent(out) :: XLO, XHI
 real :: dx

 dx = X2-X1
 XLO = X1 - 0.1*dx
 XHI = X2 + 0.1*dx
 if (XLO.lt.0. .and. X1.ge.0.) XLO = 0.
 if (XHI.gt.0. .and. X2.le.0.) XHI = 0.

end subroutine PGRNGE

!------------------------------------------------------------------------
! Module: PGSAH -- set arrow-head style
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGSAH (FS, ANGLE, BARB)
 use giza, only:giza_set_arrow_style
 implicit none
 integer, intent(in) :: FS
 real,    intent(in) :: ANGLE, BARB

 ! the head is solid or an outline
 call giza_set_arrow_style(merge(1,2,FS == 1), ANGLE, BARB)

end subroutine PGSAH

!------------------------------------------------------------------------
! Module: PGSAVE -- save PGPLOT attributes
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGSAVE
 use giza, only:giza_save
 implicit none

 call giza_save()

end subroutine PGSAVE

!------------------------------------------------------------------------
! Module: PGUNSA -- restore PGPLOT attributes
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGUNSA
 use giza, only:giza_restore
 implicit none

 call giza_restore()

end subroutine PGUNSA

!------------------------------------------------------------------------
! Module: PGSCF -- set character font
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGSCF (FONT)
 use, intrinsic :: iso_c_binding, only:c_int
 implicit none
 integer, intent(in) :: FONT

 interface
    subroutine set_pgplot_font(number) bind(C, name="_giza_set_pgplot_font")
      import :: c_int
      integer(kind=c_int), value, intent(in) :: number
    end subroutine set_pgplot_font
 end interface

 call set_pgplot_font(FONT)

end subroutine PGSCF

!------------------------------------------------------------------------
! Module: PGSCH -- set character height
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGSCH (SIZE)
 use giza, only:giza_set_character_height
 implicit none
 real, intent(in) :: SIZE

 call giza_set_character_height(SIZE)

end subroutine PGSCH

!------------------------------------------------------------------------
! Module: PGSCI -- set color index
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGSCI (CI)
 use giza, only:giza_set_colour_index
 implicit none
 integer, intent(in) :: CI

 call giza_set_colour_index(CI)

end subroutine PGSCI

!------------------------------------------------------------------------
! Module: PGSCIR -- set color index range
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGSCIR(ICILO, ICIHI)
 use giza, only:giza_set_colour_index_range
 implicit none
 integer, intent(in) :: ICILO, ICIHI

 call giza_set_colour_index_range(ICILO,ICIHI)

end subroutine PGSCIR

!------------------------------------------------------------------------
! Module: PGSCLP -- enable or disable clipping at edge of viewport
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGSCLP(STATE)
 use giza, only:giza_set_clipping
 integer, intent(in) :: STATE

 call giza_set_clipping(STATE)

end subroutine PGSCLP

!------------------------------------------------------------------------
! Module: PGSCR -- set color representation
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGSCR (CI, CR, CG, CB)
 use giza, only:giza_set_colour_representation
 implicit none
 integer, intent(in) :: CI
 real,    intent(in) :: CR, CG, CB

 call giza_set_colour_representation(CI, CR, CG, CB)

end subroutine PGSCR

!------------------------------------------------------------------------
! Module: PGSCRL -- scroll window
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGSCRL (DX, DY)
 use giza, only:giza_get_window,giza_set_window
 implicit none
 real, intent(in) :: DX, DY
 real :: X1, X2, Y1, Y2

 call giza_get_window(X1, X2, Y1, Y2)
 call giza_set_window(X1 + DX, X2 + DX, Y1 + DY, Y2 + DY)

end subroutine PGSCRL

!------------------------------------------------------------------------
! Module: PGSCRN -- set color representation by name
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGSCRN(CI, NAME, IER)
 use, intrinsic :: iso_c_binding, only:c_int,c_char,c_null_char
 implicit none
 integer,       intent(in)  :: CI
 character*(*), intent(in)  :: NAME
 integer,       intent(out) :: IER

 interface
    integer(kind=c_int) function set_colour_by_name(ci, name) &
         bind(C, name="_giza_set_colour_by_name")
      import :: c_int, c_char
      integer(kind=c_int), value, intent(in) :: ci
      character(kind=c_char), dimension(*), intent(in) :: name
    end function set_colour_by_name
 end interface

 IER = set_colour_by_name(CI, trim(NAME)//c_null_char)

end subroutine PGSCRN

!------------------------------------------------------------------------
! Module: PGSFS -- set fill-area style
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGSFS (FS)
 use giza, only:giza_set_fill
 implicit none
 integer, intent(in) :: FS

 call giza_set_fill(FS)

end subroutine PGSFS

!------------------------------------------------------------------------
! Module: PGSHLS -- set color representation using HLS system
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGSHLS (CI, CH, CL, CS)
 use giza, only:giza_set_colour_representation_hls
 implicit none
 integer, intent(in) :: CI
 real,    intent(in) :: CH, CL, CS
 double precision :: hue

 ! red is at 120 degrees in PGPLOT and at 0 in giza, where the hue is positive
 hue = modulo(CH + 240.d0, 360.d0)
 call giza_set_colour_representation_hls(CI, hue, dble(CL), dble(CS))

end subroutine PGSHLS

!------------------------------------------------------------------------
! Module: PGSHS -- set hatching style
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGSHS (ANGLE, SEPN, PHASE)
 use giza, only:giza_set_hatching_style
 implicit none
 real, intent(in) :: ANGLE, SEPN, PHASE

 call giza_set_hatching_style(ANGLE,SEPN,PHASE)

end subroutine PGSHS

!------------------------------------------------------------------------
! Module: PGSITF -- set image transfer function
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGSITF (ITF)
 use giza, only:giza_set_image_transfer_function
 implicit none
 integer, intent(in) :: ITF

 call giza_set_image_transfer_function(ITF)

end subroutine PGSITF

!------------------------------------------------------------------------
! Module: PGSLCT -- select an open graphics device
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGSLCT(ID)
 use giza, only:giza_select_device
 implicit none
 integer, intent(in) :: ID

 call giza_select_device(ID)

end subroutine PGSLCT

!------------------------------------------------------------------------
! Module: PGSLS -- set line style
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGSLS (LS)
 use giza, only:giza_set_line_style,giza_ls_solid,giza_ls_short_dash, &
                giza_ls_long_dash, giza_ls_dot, giza_ls_dash_dot, &
                giza_ls_dash_dot_dot_dot
 implicit none
 integer, intent(in) :: LS

 select case(LS)
 case(1)
    call giza_set_line_style(giza_ls_solid)
 case(2)
    call giza_set_line_style(giza_ls_short_dash)
 case(3)
    call giza_set_line_style(giza_ls_dash_dot)
 case(4)
    call giza_set_line_style(giza_ls_dot)
 case(5)
    call giza_set_line_style(giza_ls_dash_dot_dot_dot)
 case(6) ! extension: we allow extra line styles beyond PGPLOT
    call giza_set_line_style(giza_ls_long_dash)
 case default
    call giza_set_line_style(giza_ls_solid)
 end select

end subroutine PGSLS

!------------------------------------------------------------------------
! Module: PGSLW -- set line width
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGSLW (LW)
 use, intrinsic :: iso_c_binding, only:c_int
 implicit none
 integer, intent(in) :: LW

 interface
    subroutine set_line_width(lw) bind(C, name="_giza_set_fortran_line_width")
      import :: c_int
      integer(kind=c_int), value :: lw
    end subroutine set_line_width
 end interface

 call set_line_width(LW)

end subroutine PGSLW

!------------------------------------------------------------------------
! Module: PGSTBG -- set text background color index
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGSTBG (TBCI)
 use giza, only:giza_set_text_background
 implicit none
 integer, intent(in) :: TBCI

 call giza_set_text_background(TBCI)

end subroutine PGSTBG

!------------------------------------------------------------------------
! Module: PGSUBP -- subdivide view surface into panels
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGSUBP (NXSUB, NYSUB)
 use giza, only:giza_subpanel
 implicit none
 integer, intent(in) :: NXSUB, NYSUB

 call giza_subpanel(NXSUB, NYSUB)

end subroutine PGSUBP

!------------------------------------------------------------------------
! Module: PGSVP -- set viewport (normalized device coordinates)
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGSVP (XLEFT, XRIGHT, YBOT, YTOP)
 use giza, only:giza_set_viewport
 implicit none
 real, intent(in) :: XLEFT, XRIGHT, YBOT, YTOP

 call giza_set_viewport(XLEFT, XRIGHT, YBOT, YTOP)

end subroutine PGSVP

!------------------------------------------------------------------------
! Module: PGSWIN -- set window
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGSWIN (X1, X2, Y1, Y2)
 use giza, only:giza_set_window
 implicit none
 real, intent(in) :: X1, X2, Y1, Y2

 call giza_set_window(X1, X2, Y1, Y2)

end subroutine PGSWIN

!------------------------------------------------------------------------
! Module: PGTBOX -- draw frame and write (DD) HH MM SS.S labelling
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGTBOX (XOPT, XTICK, NXSUB, YOPT, YTICK, NYSUB)
 use, intrinsic :: iso_c_binding, only:c_char,c_float,c_int,c_null_char
 implicit none
 real,      intent(in) :: XTICK, YTICK
 integer,   intent(in) :: NXSUB, NYSUB
 character, intent(in) :: XOPT*(*), YOPT*(*)

 interface
    subroutine box_time(xopt,xtick,nxsub,yopt,ytick,nysub) bind(C, name="giza_box_time_float")
      import :: c_char, c_float, c_int
      character(kind=c_char), intent(in) :: xopt(*),yopt(*)
      real(kind=c_float), intent(in), value :: xtick,ytick
      integer(kind=c_int), intent(in), value :: nxsub,nysub
    end subroutine box_time
 end interface

 ! PGSWIN rounds the limits to single precision, and giza_box_time_float allows for that also
 ! at large times, where giza_box_time does not
 call box_time(trim(XOPT)//c_null_char, XTICK, NXSUB, &
               trim(YOPT)//c_null_char, YTICK, NYSUB)

end subroutine PGTBOX

!------------------------------------------------------------------------
! Module: PGTEXT -- write text (horizontal, left-justified)
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGTEXT (X, Y, TEXT)
 use giza, only:giza_text
 implicit none
 real,          intent(in) :: X, Y
 character*(*), intent(in) :: TEXT

 call giza_text(X, Y, TEXT(:LEN_TRIM(TEXT)))

end subroutine PGTEXT

!------------------------------------------------------------------------
! Module: PGTICK -- draw a single tick mark on an axis
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGTICK (X1, Y1, X2, Y2, V, TIKL, TIKR, DISP, ORIENT, STR)
 use giza, only:giza_tick
 implicit none
 real, intent(in) :: X1, Y1, X2, Y2, V, TIKL, TIKR, DISP, ORIENT
 character*(*), intent(in) :: STR

 call giza_tick(X1, Y1, X2, Y2, V, TIKL, TIKR, DISP, ORIENT, STR)

end subroutine PGTICK

!------------------------------------------------------------------------
! Module: PGUPDT -- update display
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGUPDT
 use giza, only:giza_flush_buffer
 implicit none

 call giza_flush_buffer()

end subroutine PGUPDT

!------------------------------------------------------------------------
! Module: PGVECT -- vector map of a 2D data array, with blanking
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGVECT (A, B, IDIM, JDIM, I1, I2, J1, J2, C, NC, TR, BLANK)
 use giza,       only:giza_vector
 use gizapgplot, only:convert_tr_to_affine
 implicit none
 integer, intent(in) :: IDIM, JDIM, I1, I2, J1, J2, NC
 real,    intent(in) :: A(IDIM,JDIM), B(IDIM, JDIM), TR(6), BLANK, C
 real                :: affine(6)

 call convert_tr_to_affine(tr,affine)
 call giza_vector(idim,jdim,a,b,i1-1,i2-1,j1-1,j2-1,c,nc,affine,blank)

end subroutine PGVECT

!------------------------------------------------------------------------
! Module: PGVSIZ -- set viewport (inches)
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGVSIZ (XLEFT, XRIGHT, YBOT, YTOP)
 use giza, only:giza_set_viewport_inches
 implicit none
 real, intent(in) :: XLEFT, XRIGHT, YBOT, YTOP

 call giza_set_viewport_inches(XLEFT, XRIGHT, YBOT, YTOP)

end subroutine PGVSIZ

!------------------------------------------------------------------------
! Module: PGVSTD -- set standard (default) viewport
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGVSTD
 use giza, only:giza_set_viewport_default
 implicit none

 call giza_set_viewport_default()

end subroutine PGVSTD

!------------------------------------------------------------------------
! Module: PGWEDG -- annotate an image plot with a wedge
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGWEDG(SIDE, DISP, WIDTH, FG, BG, LABEL)
 use, intrinsic :: iso_c_binding, only:c_float,c_char,c_null_char
 implicit none
 character *(*), intent(in) :: SIDE,LABEL
 real,           intent(in) :: DISP, WIDTH, FG, BG

 interface
    subroutine draw_wedge(side,disp,width,fg,bg,label) bind(C, name="_giza_draw_wedge")
      import :: c_float, c_char
      character(kind=c_char), dimension(*), intent(in) :: side, label
      real(kind=c_float), value, intent(in) :: disp,width,fg,bg
    end subroutine draw_wedge
 end interface

 call draw_wedge(SIDE//c_null_char, DISP, WIDTH, FG, BG, LABEL//c_null_char)

end subroutine PGWEDG

!------------------------------------------------------------------------
! Module: PGWNAD -- set window and adjust viewport to same aspect ratio
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGWNAD (X1, X2, Y1, Y2)
 use giza, only:giza_set_window_equal_scale
 implicit none
 real, intent(in) :: X1, X2, Y1, Y2

 call giza_set_window_equal_scale(X1, X2, Y1, Y2)

end subroutine PGWNAD

!------------------------------------------------------------------------
! Module: PGADVANCE -- non-standard alias for PGPAGE
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGADVANCE
 implicit none

 call PGPAGE

end subroutine PGADVANCE

!------------------------------------------------------------------------
! Module: PGBEGIN -- non-standard alias for PGBEG
! Status: IMPLEMENTED
!------------------------------------------------------------------------
integer function PGBEGIN (UNIT, FILE, NXSUB, NYSUB)
 implicit none
 integer,       intent(in) :: UNIT
 character*(*), intent(in) :: FILE
 integer,       intent(in) :: NXSUB, NYSUB
 integer, external :: PGBEG

 PGBEGIN = PGBEG(UNIT,FILE,NXSUB,NYSUB)

end function PGBEGIN

!------------------------------------------------------------------------
! Module: PGCURSE -- non-standard alias for PGCURS
! Status: IMPLEMENTED
!------------------------------------------------------------------------
integer function PGCURSE (X, Y, CH)
 implicit none
 real,        intent(inout) :: X, Y
 character*1, intent(inout) :: CH
 integer, external :: PGCURS

 PGCURSE = PGCURS(X, Y, CH)

end function PGCURSE

!------------------------------------------------------------------------
! Module: PGLABEL -- non-standard alias for PGLAB
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGLABEL (XLBL, YLBL, TOPLBL)
 implicit none
 character*(*), intent(in) :: XLBL, YLBL, TOPLBL

 call PGLAB(XLBL, YLBL, TOPLBL)

end subroutine PGLABEL

!------------------------------------------------------------------------
! Module: PGMTEXT -- non-standard alias for PGMTXT
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGMTEXT (SIDE, DISP, COORD, FJUST, TEXT)
 implicit none
 character*(*), intent(in) :: SIDE, TEXT
 real,          intent(in) :: DISP, COORD, FJUST

 call PGMTXT(SIDE, DISP, COORD, FJUST, TEXT)

end subroutine PGMTEXT

!------------------------------------------------------------------------
! Module: PGNCURSE -- non-standard alias for PGNCUR
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGNCURSE (MAXPT, NPT, X, Y, SYMBOL)
 implicit none
 integer, intent(in)  :: MAXPT
 integer, intent(out) :: NPT
 real,    intent(out) :: X(*), Y(*)
 integer, intent(in)  :: SYMBOL

 CALL PGNCUR(MAXPT, NPT, X, Y, SYMBOL)

end subroutine PGNCURSE

!------------------------------------------------------------------------
! Module: PGPAPER -- non-standard alias for PGPAP
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGPAPER (WIDTH, ASPECT)
 implicit none
 real, intent(in) :: WIDTH, ASPECT

 call PGPAP(WIDTH, ASPECT)

end subroutine PGPAPER

!------------------------------------------------------------------------
! Module: PGPOINT -- non-standard alias for PGPT
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGPOINT (N, XPTS, YPTS, SYMBOL)
 implicit none
 integer, intent(in) :: N
 real,    intent(in) :: XPTS(*), YPTS(*)
 integer, intent(in) :: SYMBOL

 call PGPT(N, XPTS, YPTS, SYMBOL)

end subroutine PGPOINT

!------------------------------------------------------------------------
! Module: PGPTEXT -- non-standard alias for PGPTXT
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGPTEXT (X, Y, ANGLE, FJUST, TEXT)
 implicit none
 real, intent(in) :: X, Y, ANGLE, FJUST
 character*(*), intent(in) :: TEXT

 call PGPTXT(X, Y, ANGLE, FJUST, TEXT)

end subroutine PGPTEXT

!------------------------------------------------------------------------
! Module: PGVPORT -- non-standard alias for PGSVP
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGVPORT (XLEFT, XRIGHT, YBOT, YTOP)
 implicit none
 real, intent(in) :: XLEFT, XRIGHT, YBOT, YTOP

 call PGSVP(XLEFT, XRIGHT, YBOT, YTOP)

end subroutine PGVPORT

!------------------------------------------------------------------------
! Module: PGVSIZE -- non-standard alias for PGVSIZ
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGVSIZE (XLEFT, XRIGHT, YBOT, YTOP)
 implicit none
 real, intent(in) :: XLEFT, XRIGHT, YBOT, YTOP

 call PGVSIZ(XLEFT, XRIGHT, YBOT, YTOP)

end subroutine PGVSIZE

!------------------------------------------------------------------------
! Module: PGVSTAND -- non-standard alias for PGVSTD
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGVSTAND
 implicit none

 call PGVSTD

end subroutine PGVSTAND

!------------------------------------------------------------------------
! Module: PGWINDOW -- non-standard alias for PGSWIN
! Status: IMPLEMENTED
!------------------------------------------------------------------------
subroutine PGWINDOW (X1, X2, Y1, Y2)
 implicit none
 real, intent(in) :: X1, X2, Y1, Y2

 call PGSWIN(X1, X2, Y1, Y2)

end subroutine PGWINDOW
