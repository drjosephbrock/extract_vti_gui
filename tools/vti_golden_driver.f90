!===============================================================================
! Writes the reference files tests/data/f90_*.vti with the format spec's own
! writer (docs/vti_writer.f90). tests/test_vti_writer.cpp builds the same
! arrays and requires the C++ writer's output to match these files byte for byte.
! Run tools/make_vti_goldens.sh; don't run this directly.
!===============================================================================
program vti_golden_driver
  use, intrinsic :: iso_fortran_env, only: int32, int64, real32, real64
  use vti_writer
  implicit none

  integer, parameter :: nx = 3, ny = 2, nz = 2
  integer(int32) :: a32(nx, ny, nz)
  integer(int64) :: a64(nx, ny, nz)
  real(real32)   :: r32(nx, ny, nz)
  real(real64)   :: r64(nx, ny, nz)
  real(real64)   :: origin(3), spacing(3)
  integer :: i, j, k

  do k = 1, nz
    do j = 1, ny
      do i = 1, nx
        a32(i, j, k) = (i - 1) + 10 * (j - 1) + 100 * (k - 1) - 50
        a64(i, j, k) = int(a32(i, j, k), int64) * 10000000000_int64
        r32(i, j, k) = real(a32(i, j, k), real32) + 0.25_real32
        r64(i, j, k) = real(a32(i, j, k), real64) / 3.0_real64
      end do
    end do
  end do

  origin  = [-1.5_real64, 0.25_real64, 3.0_real64]
  spacing = [0.1_real64, 0.2_real64, 0.3_real64]

  call write_vti_cell_scalar('f90_int32.vti',   a32, origin, spacing)
  call write_vti_cell_scalar('f90_int64.vti',   a64, origin, spacing, 'big')
  call write_vti_cell_scalar('f90_float32.vti', r32, origin, spacing, 'pressure')
  call write_vti_cell_scalar('f90_float64.vti', r64, [0.0_real64, 0.0_real64, 0.0_real64], &
                             [1.0_real64 / 64, 0.75_real64 / 48, 0.5_real64 / 32], 'third')
end program vti_golden_driver
