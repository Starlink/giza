!
! PGBEG's return value, the device names reported by PGQINF
! and the list of device types given by PGQNDT and PGQDT
!
program test_pgbeg
 implicit none
 integer, external :: PGBEG, PGOPEN
 integer :: nfail, n, ndev, i, id, tlen, dlen, inter, ier, first, second
 logical :: there
 character(len=64) :: text, dtype, ddescr
 logical :: found

 nfail = 0

 if (PGBEG(0,'a.ps/VCPS',1,1) /= 1) nfail = nfail + 1
 if (PGBEG(0,'b.ps/VCPS/APPEND',1,1) /= 1) nfail = nfail + 1   ! closes a.ps first
 call PGQINF('TYPE', text, n)
 if (text(1:n) /= 'VCPS') nfail = nfail + 1
 call PGQINF('DEV/TYPE', text, n)
 if (text(1:n) /= 'b.ps/VCPS') nfail = nfail + 1
 call PGQINF('HARDCOPY', text, n)
 if (text(1:n) /= 'YES') nfail = nfail + 1
 call PGEND

 ! a name with a directory is quoted
 if (PGBEG(0,'./b.ps/VCPS',1,1) /= 1) nfail = nfail + 1
 call PGQINF('DEV/TYPE', text, n)
 if (text(1:n) /= '"./b.ps"/VCPS') nfail = nfail + 1
 call PGEND

 ! PGBEG closes every open device
 ier = PGOPEN('c.ps/PS')
 ier = PGOPEN('d.ps/PS')
 if (PGBEG(0,'/NULL',2,1) /= 1) nfail = nfail + 1
 call PGQID(id)
 if (id /= 1) nfail = nfail + 1
 call PGQINF('TYPE', text, n)
 if (text(1:n) /= 'NULL') nfail = nfail + 1
 call PGEND

 ! PGCLOS closes the current device only, PGEND all of them
 call remove('e.ps')
 call remove('f.ps')
 first = PGOPEN('e.ps/PS')
 call PGPAGE
 second = PGOPEN('f.ps/PS')
 call PGPAGE
 call PGCLOS
 call PGSLCT(first)
 call PGQINF('STATE', text, n)
 if (text(1:n) /= 'OPEN') nfail = nfail + 1
 second = PGOPEN('f.ps/PS')
 call PGEND
 call PGQINF('STATE', text, n)
 if (text(1:n) /= 'CLOSED') nfail = nfail + 1
 call PGSLCT(first)
 call PGQINF('STATE', text, n)
 if (text(1:n) /= 'CLOSED') nfail = nfail + 1
 call PGSLCT(second)
 call PGQINF('STATE', text, n)
 if (text(1:n) /= 'CLOSED') nfail = nfail + 1
 inquire(file='e.ps', exist=there)
 if (.not.there) nfail = nfail + 1
 inquire(file='f.ps', exist=there)
 if (.not.there) nfail = nfail + 1

 ! a failure leaves the library usable
 if (PGBEG(0,'a/NOSUCH',1,1) == 1) nfail = nfail + 1
 if (PGBEG(0,'/NULL',1,1) /= 1) nfail = nfail + 1
 call PGEND

 call PGQNDT(ndev)
 found = .false.
 do i = 1, ndev
    call PGQDT(i, dtype, tlen, ddescr, dlen, inter)
    if (tlen /= len_trim(dtype) .or. dtype(1:1) /= '/') nfail = nfail + 1
    if (dlen /= len_trim(ddescr) .or. ddescr(1:1) /= '(') nfail = nfail + 1
    if (dtype(1:tlen) == '/VCPS') then
       found = .true.
       if (inter /= 0) nfail = nfail + 1
    end if
 end do
 if (.not.found) nfail = nfail + 1
 call PGQDT(ndev+1, dtype, tlen, ddescr, dlen, inter)
 if (tlen /= 0 .or. dlen /= 0 .or. inter /= 1) nfail = nfail + 1
 if (dtype /= 'error' .or. ddescr /= ' ') nfail = nfail + 1

 if (nfail > 0) then
    print*,'test-pgbeg: ',nfail,' checks failed'
    stop 1
 end if

contains

 ! delete a file left by an earlier run
 subroutine remove(name)
  character*(*), intent(in) :: name
  integer :: unit, ios

  open(newunit=unit, file=name, status='old', iostat=ios)
  if (ios == 0) close(unit, status='delete')

 end subroutine remove

end program test_pgbeg
