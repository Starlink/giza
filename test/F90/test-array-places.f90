! giza test program — see COPYING.LESSER in the top-level directory.
! This library is free software; redistribute under the terms of the
! GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
!
program test_array_places
! Test the places that TR gives to the elements of an array, for a range that
! starts with the first one and for others. An image has element (I,J) in the
! parallelogram from I-0.5 to I+0.5 and from J-0.5 to J+0.5, and nothing for
! elements that are not in the range
 use, intrinsic :: iso_c_binding, only:c_ptr,c_int,c_char,c_int8_t,c_null_char,c_f_pointer
 implicit none
 character(len=*), parameter :: file = 'test-array-places.png'
 integer, parameter :: ni = 8, nj = 6, first_index = 16
 real, parameter    :: xmin = -4., xmax = 12., ymin = -4., ymax = 12.
 real, parameter    :: plain(6)      = (/ 0., 1., 0., 0., 0., 1. /)
 real, parameter    :: reflected(6)  = (/ 9., -1., 0., 0., 0., 1. /)
 real, parameter    :: turned(6)     = (/ 3., 0.8, -0.6, -1.5, 0.6, 0.8 /)
 real, parameter    :: transposed(6) = (/ 0., 0., 1., 0., 1., 0. /)
 real, parameter    :: sheared(6)    = (/ 0., 0.75, 0.5, 1., 0., 1. /)
 real    :: a(ni,nj)
 integer :: i, j, nfail

 ! the page that was read last
 type(c_ptr) :: surface
 integer(kind=c_int8_t), pointer :: bytes(:)
 integer :: width, height, stride

 ! only what is needed of cairo, to read the pixels
 interface
    type(c_ptr) function read_png(name) bind(C, name="cairo_image_surface_create_from_png")
      import :: c_ptr, c_char
      character(kind=c_char), intent(in) :: name(*)
    end function read_png

    type(c_ptr) function get_data(surface) bind(C, name="cairo_image_surface_get_data")
      import :: c_ptr
      type(c_ptr), value, intent(in) :: surface
    end function get_data

    integer(kind=c_int) function get_width(surface) bind(C, name="cairo_image_surface_get_width")
      import :: c_ptr, c_int
      type(c_ptr), value, intent(in) :: surface
    end function get_width

    integer(kind=c_int) function get_height(surface) bind(C, name="cairo_image_surface_get_height")
      import :: c_ptr, c_int
      type(c_ptr), value, intent(in) :: surface
    end function get_height

    integer(kind=c_int) function get_stride(surface) bind(C, name="cairo_image_surface_get_stride")
      import :: c_ptr, c_int
      type(c_ptr), value, intent(in) :: surface
    end function get_stride

    subroutine destroy(surface) bind(C, name="cairo_surface_destroy")
      import :: c_ptr
      type(c_ptr), value, intent(in) :: surface
    end subroutine destroy
 end interface

 do j = 1, nj
    do i = 1, ni
       a(i,j) = real(i + ni*(j-1))
    enddo
 enddo

 nfail = 0
 call check_all('plain', plain)
 call check_all('reflected', reflected)
 call check_all('turned', turned)
 call check_all('transposed', transposed)
 call check_all('sheared', sheared)

 if (nfail > 0) stop 1
 write(*,*) 'test of the places of array elements passed'

contains

 subroutine check_all(text, tr)
  character(len=*), intent(in) :: text
  real,             intent(in) :: tr(6)

  call check(text, tr, 1, ni, 1, nj)
  call check(text, tr, 3, 7, 2, 5)
  call check(text, tr, 4, 4, 6, 6)
 end subroutine check_all

 ! Draw a range of the elements with both routines, and look at the pixels
 subroutine check(text, tr, i1, i2, j1, j2)
  character(len=*), intent(in) :: text
  real,             intent(in) :: tr(6)
  integer,          intent(in) :: i1, i2, j1, j2
  integer, external :: pgopen
  integer :: ci

  if (pgopen(file//'/PNG') <= 0) stop 2
  call open_window
  ! one color for each element
  call pgscir(first_index, first_index + ni*nj - 1)
  do ci = first_index, first_index + ni*nj - 1
     call pgscr(ci, 0.9, real(ci - first_index + 1)*5./255., 0.2)
  enddo
  call pgimag(a, ni, nj, i1, i2, j1, j2, 1., real(ni*nj), tr)
  call pgclos
  call look('PGIMAG, '//text, tr, i1, i2, j1, j2)

  ! levels beyond the values, so that no element has the color of the page
  if (pgopen(file//'/PNG') <= 0) stop 2
  call open_window
  call pggray(a, ni, nj, i1, i2, j1, j2, -1., real(ni*nj + 2), tr)
  call pgclos
  call look('PGGRAY, '//text, tr, i1, i2, j1, j2)
 end subroutine check

 ! A new page with a window that is all of it
 subroutine open_window
  call pgpage
  call pgsvp(0., 1., 0., 1.)
  call pgswin(xmin, xmax, ymin, ymax)
 end subroutine open_window

 subroutine look(text, tr, i1, i2, j1, j2)
  character(len=*), intent(in) :: text
  real,             intent(in) :: tr(6)
  integer,          intent(in) :: i1, i2, j1, j2
  ! the middle of an element, and near its corners
  real, parameter :: di(5) = (/ 0., -0.4, 0.4, -0.4, 0.4 /), dj(5) = (/ 0., -0.4, -0.4, 0.4, 0.4 /)
  integer :: k, page, green, expected, nwrong, ninverse

  call read_page
  page = pixel(1, 1)

  nwrong = 0
  ninverse = 0
  do j = 1, nj
     do i = 1, ni
        do k = 1, 5
           green = pixel( &
              int((tr(1) + tr(2)*(i + di(k)) + tr(3)*(j + dj(k)) - xmin)/(xmax - xmin)*width), &
              int((ymax - tr(4) - tr(5)*(i + di(k)) - tr(6)*(j + dj(k)))/(ymax - ymin)*height))
           if (i < i1 .or. i > i2 .or. j < j1 .or. j > j2) then
              if (green /= page) then
                 nwrong = nwrong + 1
                 ninverse = ninverse + 1
              endif
           elseif (text(1:6) == 'PGIMAG') then
              if (abs(green - 5*nint(a(i,j))) > 1) nwrong = nwrong + 1
           else
              ! light on dark or dark on light, which depends on the page
              expected = nint(255.*(a(i,j) + 1.)/real(ni*nj + 3))
              if (abs(green - expected) > 2) nwrong = nwrong + 1
              if (abs(green - (255 - expected)) > 2) ninverse = ninverse + 1
           endif
        enddo
     enddo
  enddo
  if (text(1:6) == 'PGGRAY') nwrong = min(nwrong, ninverse)
  call destroy(surface)

  if (nwrong > 0) then
     write(*,'(3a,4(i0,a),i0,a)') ' FAIL ', text, ', elements ', i1, ' to ', i2, ' and ', j1, &
        ' to ', j2, ': ', nwrong, ' of 240 pixels are wrong'
     nfail = nfail + 1
  endif
 end subroutine look

 subroutine read_page
  surface = read_png(file//c_null_char)
  width  = get_width(surface)
  height = get_height(surface)
  stride = get_stride(surface)
  if (width < 1 .or. height < 1) stop 3
  call c_f_pointer(get_data(surface), bytes, (/ stride*height /))
 end subroutine read_page

 ! The green part of the pixel in a column and a row, which are counted from 0
 integer function pixel(column, row)
  integer, intent(in) :: column, row

  ! a pixel has four bytes, and green is the second or the third of them
  pixel = green_of(int(bytes(row*stride + 4*column + 1:row*stride + 4*column + 4)))
 end function pixel

 integer function green_of(four)
  integer, intent(in) :: four(4)

  if (ichar(transfer(1, 'a')) == 1) then
     green_of = iand(four(2), 255)
  else
     green_of = iand(four(3), 255)
  endif
 end function green_of

end program test_array_places
