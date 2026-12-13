!===============================================================================
! vti_writer.f90
!
! Write a cell-centered scalar on a uniform Cartesian box to a VTK XML
! ImageData (.vti) file using appended raw binary.
!===============================================================================
module vti_writer
  use, intrinsic :: iso_fortran_env, only: int32, int64, real32, real64
  implicit none
  private
  public :: write_vti_cell_scalar

  character(len=1), parameter :: lf = achar(10)

contains

  !-----------------------------------------------------------------------------
  ! cell_level(nx,ny,nz) : one value per cell (int32, int64, real32 or real64)
  ! origin(3)            : coordinates of the box's min corner (a point, not a
  !                        cell center)
  ! spacing(3)           : cell size dx, dy, dz
  ! varname              : array name shown in ParaView (default "cell_level")
  !-----------------------------------------------------------------------------
  subroutine write_vti_cell_scalar(filename, cell_level, origin, spacing, varname)
    character(len=*), intent(in)           :: filename
    class(*),         intent(in)           :: cell_level(:,:,:)
    real(real64),     intent(in)           :: origin(3), spacing(3)
    character(len=*), intent(in), optional :: varname

    integer                       :: u, nx, ny, nz
    integer(int64)                :: nbytes
    character(len=:), allocatable :: name, vtk_type
    character(len=128)            :: extent
    character(len=256)            :: org, spc

    name = 'cell_level'
    if (present(varname)) name = varname

    nx = size(cell_level, 1)
    ny = size(cell_level, 2)
    nz = size(cell_level, 3)

    select type (cell_level)
    type is (integer(int32)); vtk_type = 'Int32'
    type is (integer(int64)); vtk_type = 'Int64'
    type is (real(real32));   vtk_type = 'Float32'
    type is (real(real64));   vtk_type = 'Float64'
    class default
      error stop 'write_vti_cell_scalar: unsupported type'
    end select

    nbytes = int(size(cell_level), int64) * int(storage_size(cell_level) / 8, int64)

    ! Extents are in POINT indices: nx cells span points 0..nx
    write(extent, '(i0,1x,i0,1x,i0,1x,i0,1x,i0,1x,i0)') 0, nx, 0, ny, 0, nz
    write(org, '(es23.15,1x,es23.15,1x,es23.15)') origin
    write(spc, '(es23.15,1x,es23.15,1x,es23.15)') spacing

    ! Stream access lets us mix XML text and raw binary in one file
    open(newunit=u, file=filename, access='stream', form='unformatted', status='replace', action='write')

    write(u) '<?xml version="1.0"?>' // lf
    write(u) '<VTKFile type="ImageData" version="1.0" byte_order="' // byte_order() // '" header_type="UInt64">' // lf
    write(u) '  <ImageData WholeExtent="' // trim(extent) // '" Origin="'  // trim(adjustl(org)) // '" Spacing="' // trim(adjustl(spc)) // '">' // lf
    write(u) '    <Piece Extent="' // trim(extent) // '">' // lf
    write(u) '      <CellData Scalars="' // name // '">' // lf
    write(u) '        <DataArray type="' // vtk_type // '" Name="' // name // '" NumberOfComponents="1" format="appended" offset="0"/>' // lf
    write(u) '      </CellData>' // lf
    write(u) '    </Piece>' // lf
    write(u) '  </ImageData>' // lf
    write(u) '  <AppendedData encoding="raw">' // lf

    ! '_' marks the start of binary data; each block is [UInt64 byte count][data]
    write(u) '_'
    write(u) nbytes

    ! Fortran column-major order == VTK order (i fastest, then j, then k)
    select type (cell_level)
    type is (integer(int32)); write(u) cell_level
    type is (integer(int64)); write(u) cell_level
    type is (real(real32));   write(u) cell_level
    type is (real(real64));   write(u) cell_level
    end select

    write(u) lf // '  </AppendedData>' // lf
    write(u) '</VTKFile>' // lf

    close(u)
  end subroutine write_vti_cell_scalar

  !-----------------------------------------------------------------------------
  function byte_order() result(s)
    character(len=:), allocatable :: s
    if (transfer(1_int32, 'a') == achar(1)) then
      s = 'LittleEndian'
    else
      s = 'BigEndian'
    end if
  end function byte_order

end module vti_writer


!===============================================================================
! Example main
!===============================================================================
program vti_demo
  use, intrinsic :: iso_fortran_env, only: int32, real64
  use vti_writer
  implicit none

  integer, parameter :: nx = 64, ny = 48, nz = 32
  integer(int32), allocatable :: cell_level(:,:,:)
  real(real64) :: origin(3), spacing(3), xc, yc, zc, r
  integer :: i, j, k

  origin  = [0.0_real64, 0.0_real64, 0.0_real64]
  spacing = [1.0_real64/nx, 0.75_real64/ny, 0.5_real64/nz]

  allocate(cell_level(nx, ny, nz))

  ! Fill with example sphere
  do k = 1, nz
    do j = 1, ny
      do i = 1, nx
        xc = origin(1) + (i - 0.5_real64) * spacing(1)   ! cell center
        yc = origin(2) + (j - 0.5_real64) * spacing(2)
        zc = origin(3) + (k - 0.5_real64) * spacing(3)
        r  = sqrt((xc-0.5_real64)**2 + (yc-0.375_real64)**2 + (zc-0.25_real64)**2)
        cell_level(i, j, k) = max(0, 4 - int(r / 0.08_real64))
      end do
    end do
  end do

  call write_vti_cell_scalar('cell_level.vti', cell_level, origin, spacing)
  print '(a)', 'Wrote cell_level.vti'
end program vti_demo
